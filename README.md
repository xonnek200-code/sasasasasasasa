# Wii Croissant

A chess GUI for the Nintendo Wii, written in C and inspired by
[En Croissant](https://github.com/franciscoBSalgueiro/en-croissant) (GPL-3.0, so this is too).

## Features
- Wii Menu look and feel with the Wiimote hand pointer
- Play a built-in engine (6 levels) with the **Wiimote pointer** (or D-pad / GameCube pad)
- **Online multiplayer** (quick match / private room) through a tiny Node server
- Review PGN games from SD/USB (`sd:/apps/wii-croissant/pgn/*.pgn`) plus 4 built-in famous games
- ECO opening names for the current position (3,641 lines from En Croissant's own `a–e.tsv`)
- One-button engine analysis (1 button): eval bar, best-move highlight, principal variation
- Takeback, board flip, promotion picker, draw detection (stalemate, 50-move, repetition, material)
- cburnett piece set taken from En Croissant

Not ported (these need a PC): databases, Lichess/Chess.com OAuth, external UCI engines,
the vision/board-scan model, tabs, themes.

## Look
The UI copies the Wii Menu: brushed-metal background, rounded channel tiles with a blue selection glow,
the curved bottom bar with clock/date, the round **Wii** and mail buttons, "Wii Menu" pill buttons and the
blue hand pointer (with the "1") that follows the Wiimote and rolls with it.

![menu](docs/menu.png) ![lobby](docs/lobby.png) ![game](docs/game.png)

## Online play
1. On a PC (or any machine/VPS): `node server/server.js` (Node 14+, no packages; see `server/README.md`).
2. On the Wii: **Server** tile (or *Play online -> Change*) -> type the server's `ip:port` with the on-screen keypad.
   It is saved in `sd:/apps/wii-croissant/server.txt`.
3. **Play online -> Quick match** pairs you with the next waiting player; **Private room** pairs two people who type the same number.
   Both consoles can be on the same server, or one can be the PC test build (below).

Localhost: use `127.0.0.1:7777` with the PC build or Dolphin on the same machine (if Dolphin does not route it, use the PC's LAN IP).
A real Wii needs the PC's LAN IP and TCP 7777 open in the firewall. In an online game: Resign (asks twice), Draw (offer/accept), Flip; no takebacks, no engine hints.

## Controls
| | Play | Review |
|---|---|---|
| Pointer | click squares / buttons | click a move, the buttons, the list |
| D-pad | move cursor | step through game |
| A | select / move | - |
| B | cancel | back |
| - | take back (online: resign) | previous game |
| + | (online: offer draw) | next game |
| 1 | hint / analyse | analyse |
| 2 | flip board | flip board |
| Home | menu | back |

GameCube pad: D-pad, A, B, X = 1, Y = 2, L = -, R = +, Start = Home.

## Build
```
dkp-pacman -S wii-dev            # devkitPPC + libogc + libfat + wiiuse
make                             # produces boot.dol
make run                         # sends it to the Wii via wiiload
```
Copy `boot.dol` + `meta.xml` to `sd:/apps/wii-croissant/` for the Homebrew Channel. The GitHub workflow builds it too.

Assets are generated: `python3 tools/make_ui.py data source tools/assets/pointer.webp` (Pillow, numpy, scipy)
writes `data/*.bin` and `source/ui_atlas.h`. The hand pointer is `tools/assets/pointer.webp`. Font: Fira Sans (SIL OFL 1.1).

## Why C, and why a 0x88 board
The Wii's Broadway CPU is a 32-bit PowerPC at 729 MHz with no SIMD you can use for
chess. 64-bit bitboards become pairs of 32-bit operations and there is no fast
bit-scan, so the engine uses a 0x88 mailbox board with 8-bit squares instead.
Plain C99 with no allocation in the search keeps the code predictable on a 24 MB MEM1 heap.
Engine: iterative deepening, PVS, transposition table (8 MB), null-move, LMR,
killer/history ordering, quiescence, tapered PST evaluation. Search runs on an LWP thread
so the UI never blocks.

## Status / honesty
- Engine, SAN/PGN parser and opening book are verified on a PC (perft, sample games, ECO lines).
- **Not compiled for the Wii yet**: no devkitPPC was available. `gfx_gx.c` (GX backend) and the libogc branch of
  `netclient.c` (`net_init/net_connect/net_poll/...`) are written from the libogc API and need a first real build/run;
  the GitHub workflow will show compile errors if any. Everything else is portable C and was run on a PC.
- PC test harness (`make -f Makefile.host wc_host`): runs the real `main.c` with a software renderer that decodes the same
  texture files the Wii loads, plus scripted input (`WC_SCRIPT=file`, commands in `host/shim.c`). With it I played engine games,
  walked every screen, and played a full online game (moves, flip, resign, private room) between two instances and
  the server; AddressSanitizer/UBSan runs were clean. The server protocol has its own test: `node server/test.js`.
- Texture formats (RGBA8 / IA8 / RGB5A3 tiling) follow the GX layouts; if colours look scrambled on hardware, `tools/make_ui.py` `enc_*` is where to look.
- Output is 4:3; on a 16:9 Wii setting it will be stretched.

## Tests (PC)
`make -f Makefile.host test` (engine/PGN), `node server/test.js` (protocol), `make -f Makefile.host ui` (UI harness)

## Regenerating assets
`tools/make_pieces.py` (needs cairosvg + Pillow), `tools/make_ui.py`, `make -f Makefile.host openings`.
