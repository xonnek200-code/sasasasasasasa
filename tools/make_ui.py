#!/usr/bin/env python3
"""Bake the Wii-Menu-style UI assets for Wii Croissant.

    python3 tools/make_ui.py data source tools/assets/pointer.webp

Writes (GX texture formats, big-endian, 4x4 tiles):
    data/ui.bin      RGBA8   sprite sheet (tiles, cards, pills, round buttons, pointer, icons)
    data/bar.bin     RGBA8   640x136 bottom bar with the curved blue line (main menu)
    data/barsm.bin   RGBA8   640x64  flat variant used on in-game screens
    data/bg.bin      IA8     128x128 tileable brushed-metal noise (drawn over a gradient)
    data/font_s.bin  IA8     Fira Sans Medium atlas, 1.5x  (used for text scale <= 1.2)
    data/font_l.bin  IA8     Fira Sans Medium atlas, 3x    (bigger text)
    source/ui_atlas.h        sprite rectangles, 9-slice margins, font metrics

Everything is drawn with signed-distance fields, so no cairo/svg is needed (Pillow + numpy only).
Font: Fira Sans (SIL OFL 1.1).  The hand pointer is the user supplied artwork (pointer.webp).
"""
import sys, math
import numpy as np
from PIL import Image, ImageDraw, ImageFont

DATA, SRC, POINTER = sys.argv[1], sys.argv[2], sys.argv[3]
FONT = "/usr/share/fonts/truetype/google-fonts/ofl/firasans/FiraSans-Medium.ttf"

# ---------------------------------------------------------------- encoders
def _tiles(a, bw, bh):
    H, W = a.shape[:2]
    assert W % bw == 0 and H % bh == 0, (W, H)
    t = a.reshape(H // bh, bh, W // bw, bw, *a.shape[2:])
    return t.transpose(0, 2, 1, 3, *range(4, t.ndim))

def enc_rgba8(img):
    a = np.asarray(img.convert("RGBA"), dtype=np.uint8)
    t = _tiles(a, 4, 4)                                    # ty, tx, 4, 4, 4(rgba)
    ar = np.stack([t[..., 3], t[..., 0]], -1).reshape(t.shape[0], t.shape[1], 32)
    gb = np.stack([t[..., 1], t[..., 2]], -1).reshape(t.shape[0], t.shape[1], 32)
    return np.concatenate([ar, gb], -1).tobytes()          # per tile: 16x(A,R) then 16x(G,B)

def enc_ia8(alpha, inten):
    a = np.stack([alpha, inten], -1).astype(np.uint8)      # high byte alpha, low byte intensity
    return _tiles(a, 4, 4).tobytes()

def save(name, data):
    open(f"{DATA}/{name}", "wb").write(data)
    print(f"{name:12s} {len(data):8d} bytes")

# ---------------------------------------------------------------- SDF helpers
def cov(d):                       # signed distance (px, negative inside) -> coverage
    return np.clip(0.5 - d, 0.0, 1.0)

def grid(w, h):
    y, x = np.mgrid[0:h, 0:w]
    return x + 0.5, y + 0.5

def sdf_rrect(w, h, x0, y0, x1, y1, r):
    X, Y = grid(w, h)
    cx, cy, bx, by = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2, (y1 - y0) / 2
    qx, qy = np.abs(X - cx) - bx + r, np.abs(Y - cy) - by + r
    return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r

def sdf_circle(w, h, cx, cy, r):
    X, Y = grid(w, h)
    return np.hypot(X - cx, Y - cy) - r

def hexc(s):
    s = s.lstrip("#")
    return np.array([int(s[i:i + 2], 16) for i in (0, 2, 4)], dtype=np.float32)

def vgrad(w, h, stops):
    """stops: [(t, '#rrggbb'), ...] -> (h, w, 3) float image"""
    ts = np.array([s[0] for s in stops]); cs = np.array([hexc(s[1]) for s in stops])
    v = (np.arange(h) + 0.5) / h
    col = np.stack([np.interp(v, ts, cs[:, k]) for k in range(3)], -1)
    return np.repeat(col[:, None, :], w, 1)

def mix(a, b, t):                 # a,b (h,w,3) or (3,), t (h,w)
    t = t[..., None]
    return a * (1 - t) + b * t

def to_img(rgb, alpha):
    out = np.zeros(rgb.shape[:2] + (4,), np.uint8)
    out[..., :3] = np.clip(rgb + 0.5, 0, 255)
    out[..., 3] = np.clip(alpha * 255 + 0.5, 0, 255)
    return Image.fromarray(out, "RGBA")

# ---------------------------------------------------------------- sprites
sprites = []                      # (name, img, margins)

def add(name, img, m=(0, 0, 0, 0)):
    sprites.append((name, img, m))

# solid white pixel block (used for flat rectangles)
add("PX", Image.new("RGBA", (4, 4), (255, 255, 255, 255)))

def make_tile(w=48, h=48, r=11):
    d = sdf_rrect(w, h, 0.5, 0.5, w - 0.5, h - 0.5, r)
    outer, inner = cov(d), cov(d + 1.4)
    fill = vgrad(w, h, [(0, "#FFFFFF"), (0.55, "#F6F7F8"), (1, "#E6E9EC")])
    # faint inner top highlight
    hl = np.clip(1 - (np.arange(h)[:, None] + 0.5 - 1.4) / 3.0, 0, 1) * inner * 0.0
    col = mix(hexc("#A9AEB3"), fill, inner)
    return to_img(col, outer)
add("TILE", make_tile(), (13, 13, 13, 13))

def make_ghost(w=48, h=48, r=11):
    d = sdf_rrect(w, h, 0.5, 0.5, w - 0.5, h - 0.5, r)
    outer, inner = cov(d), cov(d + 1.2)
    col = mix(hexc("#9EA4AA"), hexc("#FFFFFF"), inner)
    a = outer * (inner * 0.38 + (1 - inner) * 0.55)
    return to_img(col, a)
add("GHOST", make_ghost(), (13, 13, 13, 13))

def make_glow(w, h, r, pad, ring=2.0, glow=7.0, color="#35A6F2"):
    """Blue selection ring + soft glow around a rounded rect that is (w-2pad, h-2pad)."""
    d = sdf_rrect(w, h, pad, pad, w - pad, h - pad, r)
    ring_a = np.clip(ring + 0.5 - np.abs(d - 0.0) * 1.0, 0, 1)          # solid band around the outline
    ring_a = np.clip(ring - np.abs(d) + 0.5, 0, 1)
    halo = 0.55 * np.exp(-np.clip(d, 0, None) / (glow * 0.45)) * (d > 0) * 1.0
    halo = np.where(d > 0, halo, 0)
    a = np.clip(np.maximum(ring_a, halo), 0, 1)
    a[d < -ring] = 0
    col = np.zeros((h, w, 3), np.float32) + hexc(color)
    return to_img(col, a)
add("TILE_HI", make_glow(72, 72, 12, 14), (26, 26, 26, 26))

def make_card(w=64, h=64, r=14):
    d = sdf_rrect(w, h, 0.5, 0.5, w - 0.5, h - 0.5, r)
    outer, inner = cov(d), cov(d + 1.3)
    fill = vgrad(w, h, [(0, "#FFFFFF"), (1, "#F1F3F5")])
    col = mix(hexc("#BCC1C6"), fill, inner)
    return to_img(col, outer)
add("CARD", make_card(), (18, 18, 18, 18))

def make_shadow(w=72, h=72, r=14, pad=18, sigma=6.0):
    d = sdf_rrect(w, h, pad, pad, w - pad, h - pad, r)
    a = 0.5 * (1 - np.tanh(d / (sigma * 0.75))) * 0.30
    return to_img(np.zeros((h, w, 3), np.float32), a)
add("SHADOW", make_shadow(), (30, 30, 30, 30))

def make_white_rr(w=24, h=24, r=8):
    d = sdf_rrect(w, h, 0.5, 0.5, w - 0.5, h - 0.5, r)
    return to_img(np.zeros((h, w, 3), np.float32) + 255, cov(d))
add("WHITE_RR", make_white_rr(), (9, 9, 9, 9))

def make_pill(w=64, h=52):
    r = h / 2
    d = sdf_rrect(w, h, 0.5, 0.5, w - 0.5, h - 0.5, r)
    outer, inner = cov(d), cov(d + 2.2)
    fill = vgrad(w, h, [(0, "#FFFFFF"), (0.5, "#EEF2F6"), (0.52, "#DFE7EF"), (1, "#C9D8E6")])
    # glossy upper highlight
    dh = sdf_rrect(w, h, 4, 3, w - 4, h * 0.52, (h * 0.52 - 3) / 2)
    fill = mix(fill, np.zeros_like(fill) + 255, cov(dh) * 0.7)
    col = mix(hexc("#5DB6DE"), fill, inner)
    return to_img(col, outer)
add("PILL", make_pill(), (26, 0, 26, 0))

def make_pill_hi(w=64 + 24, h=52 + 24):
    r = 26
    d = sdf_rrect(w, h, 12, 12, w - 12, h - 12, r)
    ring_a = np.clip(2.8 - np.abs(d) + 0.5, 0, 1)
    halo = np.where(d > 0, 0.5 * np.exp(-np.clip(d, 0, None) / 3.2), 0)
    a = np.maximum(ring_a, halo); a[d < -2.8] = 0
    return to_img(np.zeros((h, w, 3), np.float32) + hexc("#35A6F2"), a)
add("PILL_HI", make_pill_hi(), (38, 38, 38, 38))

def make_circle(n=64, ring=3.0):
    c = n / 2
    d = sdf_circle(n, n, c, c, c - 0.5)
    outer, inner = cov(d), cov(d + ring)
    X, Y = grid(n, n)
    rad = np.hypot(X - c, Y - c) / c
    fill = np.zeros((n, n, 3), np.float32) + hexc("#FFFFFF")
    fill = mix(fill, np.zeros_like(fill) + hexc("#DCE2E8"), np.clip((rad - 0.35) / 0.65, 0, 1) ** 1.6)
    col = mix(hexc("#72C3E3"), fill, inner)
    return to_img(col, outer)
add("CIRCLE", make_circle())

def make_circle_hi(n=88):
    c = n / 2
    d = sdf_circle(n, n, c, c, 32)
    ring_a = np.clip(3.0 - np.abs(d) + 0.5, 0, 1)
    halo = np.where(d > 0, 0.5 * np.exp(-np.clip(d, 0, None) / 3.5), 0)
    a = np.maximum(ring_a, halo); a[d < -3.0] = 0
    return to_img(np.zeros((n, n, 3), np.float32) + hexc("#35A6F2"), a)
add("CIRCLE_HI", make_circle_hi())

def make_dot(n=16):
    d = sdf_circle(n, n, n / 2, n / 2, n / 2 - 0.5)
    return to_img(np.zeros((n, n, 3), np.float32) + 255, cov(d))
add("DOT", make_dot())

def arrow(left):
    w, h, ss = 16, 16, 8
    im = Image.new("L", (w * ss, h * ss), 0)
    d = ImageDraw.Draw(im)
    pts = [(11, 2.5), (11, 13.5), (3.5, 8)] if left else [(5, 2.5), (5, 13.5), (12.5, 8)]
    d.polygon([(x * ss, y * ss) for x, y in pts], fill=255)
    a = np.asarray(im.resize((w, h), Image.BOX), dtype=np.float32) / 255
    return to_img(np.zeros((h, w, 3), np.float32) + 255, a)
add("ARROW_L", arrow(True)); add("ARROW_R", arrow(False))

def make_envelope(w=48, h=34):
    ss = 8
    base = Image.new("L", (w * ss, h * ss), 0); d = ImageDraw.Draw(base)
    d.rounded_rectangle([2 * ss, 3 * ss, (w - 2) * ss, (h - 3) * ss], radius=3 * ss, fill=255)
    body = np.asarray(base.resize((w, h), Image.BOX), np.float32) / 255
    flap = Image.new("L", (w * ss, h * ss), 0); d = ImageDraw.Draw(flap)
    d.line([(3.5 * ss, 5.5 * ss), (w / 2 * ss, 18 * ss), ((w - 3.5) * ss, 5.5 * ss)], fill=255, width=int(2.4 * ss))
    fl = np.asarray(flap.resize((w, h), Image.BOX), np.float32) / 255
    col = mix(np.zeros((h, w, 3), np.float32) + hexc("#9FA3A6"), np.zeros((h, w, 3), np.float32) + hexc("#E9EBED"), fl)
    return to_img(col, body)
add("ENVELOPE", make_envelope())

def make_sd(w=30, h=38):
    ss = 8
    m = Image.new("L", (w * ss, h * ss), 0); d = ImageDraw.Draw(m)
    d.polygon([(x * ss, y * ss) for x, y in [(2, 5), (9, 1), (w - 2, 1), (w - 2, h - 2), (2, h - 2)]], fill=255)
    a = np.asarray(m.resize((w, h), Image.BOX), np.float32) / 255
    lab = Image.new("L", (w * ss, h * ss), 0); d = ImageDraw.Draw(lab)
    d.rectangle([6 * ss, 14 * ss, (w - 6) * ss, 26 * ss], fill=255)
    for i in range(4):
        d.rectangle([(6 + i * 4.6) * ss, 4 * ss, (8 + i * 4.6) * ss, 9 * ss], fill=255)
    l = np.asarray(lab.resize((w, h), Image.BOX), np.float32) / 255
    col = mix(np.zeros((h, w, 3), np.float32) + hexc("#4BAEE6"), np.zeros((h, w, 3), np.float32) + hexc("#EAF6FD"), l)
    return to_img(col, a)
add("SD", make_sd())

# ---- user supplied hand pointer ("1" glove)
ptr = Image.open(POINTER).convert("RGBA")
ptr = ptr.crop(ptr.getbbox())
PH = 78
ptr = ptr.resize((round(ptr.width * PH / ptr.height), PH), Image.LANCZOS)
pa = np.asarray(ptr)[..., 3]
rows = np.where(pa.max(1) > 140)[0]
top = rows[0]
xs = np.where(pa[top:top + 3].max(0) > 140)[0]
HOT = (int(xs.mean()), int(top + 2))
# kill dark fringes: set colour of transparent pixels to nearest opaque-ish blue
arr = np.asarray(ptr).copy()
solid = arr[..., 3] > 200
from scipy import ndimage
idx = ndimage.distance_transform_edt(~solid, return_distances=False, return_indices=True)
arr[..., :3] = arr[idx[0], idx[1], :3]
ptr = Image.fromarray(arr, "RGBA")
add("POINTER", ptr)

# ---------------------------------------------------------------- pack the sheet
SW = 512
def pad4(n): return (n + 3) // 4 * 4
x = y = rowh = 0
rects = []
for name, img, m in sprites:
    w, h = img.size
    if x + w + 2 > SW:
        x, y, rowh = 0, y + rowh + 2, 0
    rects.append((name, x, y, w, h, m))
    x += w + 2; rowh = max(rowh, h)
SH = pad4(y + rowh)
sheet = Image.new("RGBA", (SW, SH), (255, 255, 255, 0))
for (name, rx, ry, rw, rh, m), (_, img, _) in zip(rects, sprites):
    sheet.paste(img, (rx, ry))
save("ui.bin", enc_rgba8(sheet))
sheet.save(f"{SRC}/../tools/ui_preview.png")

# ---------------------------------------------------------------- bottom bar
def make_bar(W, H, top0, dip, plateau=0.12, soft=0.78):
    X, Y = grid(W, H)
    t = np.abs(X - W / 2) / (W / 2)
    s = np.clip((t - plateau) / (soft - plateau), 0, 1)
    s = s * s * (3 - 2 * s)
    yc = top0 + dip * (1 - s)                         # y of the blue line at each x
    slope = np.gradient(yc, axis=1)
    dist = (Y - yc) / np.sqrt(1 + slope ** 2)         # signed vertical distance to the curve
    fill = vgrad(W, H, [(0, "#EDEEEF"), (0.35, "#E3E4E5"), (1, "#D5D6D8")])
    inner_glow = np.clip(1 - dist / 5.0, 0, 1) * (dist > 0) * 0.55
    fill = mix(fill, np.zeros_like(fill) + 255, inner_glow)
    line = np.clip(1.9 - np.abs(dist - 0.2) + 0.5, 0, 1)
    col = mix(fill, np.zeros_like(fill) + hexc("#69BDDE"), line)
    alpha = np.clip(dist + 1.4 + 0.5, 0, 1)           # everything under the line, line included
    return to_img(col, alpha)
BAR_W, BAR_H, BARSM_H = 640, 136, 64
bar = make_bar(BAR_W, BAR_H, 3.0, 54.0)
barsm = make_bar(BAR_W, BARSM_H, 3.0, 7.0, 0.2, 0.9)
save("bar.bin", enc_rgba8(bar)); save("barsm.bin", enc_rgba8(barsm))

# ---------------------------------------------------------------- brushed background
rng = np.random.default_rng(7)
BGN = 128
noise = rng.random((BGN, BGN // 8))
noise = np.repeat(noise, 8, 1)                        # horizontal streaks
for _ in range(2):                                     # periodic horizontal smoothing
    noise = (np.roll(noise, 1, 1) + noise * 2 + np.roll(noise, -1, 1)) / 4
fine = rng.random((BGN, BGN)) * 0.5
val = (noise - 0.5) * 2.2 + (fine - 0.25)
bgi = np.where(val > 0, 255, 0).astype(np.uint8)       # white or black speckle...
bga = (np.clip(np.abs(val), 0, 1) * 26).astype(np.uint8)   # ...of low alpha
save("bg.bin", enc_ia8(bga, bgi))

# ---------------------------------------------------------------- fonts
CHARS = [chr(32 + i) for i in range(95)]
NOMINAL = 18.0

def bake_font(px, cw, ch, name):
    f = ImageFont.truetype(FONT, px)
    cols, rows = 16, 6
    a = np.zeros((rows * ch, cols * cw), np.uint8)
    asc, desc = f.getmetrics()
    base = int(round((ch - (asc + desc)) / 2 + asc))
    adv = []
    for i, c in enumerate(CHARS):
        adv.append(f.getlength(c))
        if c == " ":
            continue
        im = Image.new("L", (cw, ch), 0)
        ImageDraw.Draw(im).text((cw * 0.12, base), c, font=f, fill=255, anchor="ls")
        cx, cy = (i % cols) * cw, (i // cols) * ch
        a[cy:cy + ch, cx:cx + cw] = np.asarray(im)
    save(name, enc_ia8(a, np.full_like(a, 255)))
    cap = -f.getbbox("H", anchor="ls")[1]
    return base - cap, cap, adv, a.shape[::-1]

FS = (27, 32, 40); FL = (45, 52, 62)
bs, caps, adv_s, dims_s = bake_font(FS[0], FS[1], FS[2], "font_s.bin")
bl, capl, adv_l, dims_l = bake_font(FL[0], FL[1], FL[2], "font_l.bin")
adv_nom = [round(a / (FL[0] / NOMINAL), 3) for a in adv_l]

# ---------------------------------------------------------------- header
L = []
L.append("/* GENERATED by tools/make_ui.py - do not edit. */")
L.append("#ifndef UI_ATLAS_H\n#define UI_ATLAS_H")
L.append(f"#define UI_W {SW}\n#define UI_H {SH}")
L.append(f"#define BAR_W {BAR_W}\n#define BAR_H {BAR_H}\n#define BARSM_H {BARSM_H}")
L.append(f"#define BG_N {BGN}")
L.append("enum {\n    " + ",\n    ".join("SPR_" + r[0] for r in rects) + ",\n    SPR_COUNT\n};")
L.append("typedef struct { short x, y, w, h, ml, mt, mr, mb; } SprDef;")
L.append("static const SprDef SPRS[SPR_COUNT] = {")
for name, rx, ry, rw, rh, m in rects:
    L.append(f"    {{ {rx}, {ry}, {rw}, {rh}, {m[0]}, {m[1]}, {m[2]}, {m[3]} }}, /* {name} */")
L.append("};")
L.append(f"#define POINTER_HX {HOT[0]}\n#define POINTER_HY {HOT[1]}")
L.append(f"#define FONT_NOMINAL {NOMINAL}f")
for tag, (px, cw, ch), base, dims in (("S", FS, bs, dims_s), ("L", FL, bl, dims_l)):
    L.append(f"#define FONT_{tag}_W {dims[0]}\n#define FONT_{tag}_H {dims[1]}\n#define FONT_{tag}_CW {cw}\n"
             f"#define FONT_{tag}_CH {ch}\n#define FONT_{tag}_UNIT ({px}.0f / FONT_NOMINAL)\n#define FONT_{tag}_PADX {cw * 0.12:.2f}f\n#define FONT_{tag}_TOP {base}.0f")
L.append(f"#define FONT_CAP {capl / (FL[0] / NOMINAL):.2f}f   /* cap height at scale 1.0, nominal px */")
L.append("/* advance widths (ASCII 32..126) in nominal 18px units, scale 1.0 */")
L.append("static const float FONT_ADV[95] = {" + ", ".join(f"{a}f" for a in adv_nom) + "};")
L.append("#endif")
open(f"{SRC}/ui_atlas.h", "w").write("\n".join(L) + "\n")
print("ui_atlas.h written;", len(rects), "sprites; sheet", SW, "x", SH, "pointer hotspot", HOT)
