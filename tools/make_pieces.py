#!/usr/bin/env python3
"""Rasterise En Croissant's cburnett piece set (embedded in public/pieces/cburnett.css)
into a GX RGB5A3 tiled atlas: 6 columns (P N B R Q K) x 2 rows (white, black), 64x64 each."""
import re, base64, io, struct, sys
import cairosvg
from PIL import Image

css = open(sys.argv[1]).read()
out = sys.argv[2]
S = 64
names = ["pawn", "knight", "bishop", "rook", "queen", "king"]
atlas = Image.new("RGBA", (S * 6, S * 2), (0, 0, 0, 0))
for row, colour in enumerate(["white", "black"]):
    for col, n in enumerate(names):
        m = re.search(r"\.%s\.%s\s*\{background-image:url\('data:image/svg\+xml;base64,([^']+)'" % (n, colour), css)
        svg = base64.b64decode(m.group(1))
        png = cairosvg.svg2png(bytestring=svg, output_width=S, output_height=S)
        atlas.paste(Image.open(io.BytesIO(png)).convert("RGBA"), (col * S, row * S))
atlas.save(out.replace(".bin", "_preview.png"))

W, H = atlas.size
px = atlas.load()
buf = bytearray()
for ty in range(0, H, 4):
    for tx in range(0, W, 4):
        for y in range(4):
            for x in range(4):
                r, g, b, a = px[tx + x, ty + y]
                if a >= 0xE0:
                    v = 0x8000 | ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3)
                else:
                    v = ((a >> 5) << 12) | ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4)
                buf += struct.pack(">H", v)
open(out, "wb").write(buf)
print("atlas", W, H, len(buf), "bytes")
