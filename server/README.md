# Wii Croissant server

```
node server/server.js          # listens on 0.0.0.0:7777
node server/server.js 9000     # another port
```
Needs only Node 14+ (no npm packages).

* **Same PC as Dolphin / the PC test build:** server address `127.0.0.1:7777`.
* **Real Wii on your LAN:** use the PC's LAN IP (e.g. `192.168.1.20:7777`) and allow TCP 7777 in the PC firewall.
* **Over the internet:** run it on any VPS (or forward TCP 7777 on your router) and use its public IP/hostname.

On the Wii: Main menu → **Server** tile (or *Play online → Change*) to type the address with the on-screen keypad;
it is remembered in `sd:/apps/wii-croissant/server.txt` (`host:port`, you can also edit that file by hand and use a hostname).

## Protocol (one text line per message, TCP)
| client → server | meaning |
|---|---|
| `HELLO <name>` | your display name |
| `JOIN -` / `JOIN <room>` | quick match / private room (both players use the same room text) |
| `MOVE e2e4` | a move in UCI notation (`e7e8q` promotes) |
| `RESIGN`, `DRAW` | resign; offer a draw (or accept the one on the table) |
| `PONG` | answer to `PING` |

| server → client | meaning |
|---|---|
| `WAIT <room>` | waiting for an opponent |
| `START white\|black <opponent>` | game begins, you play that colour |
| `MOVE <uci>`, `RESIGN`, `DRAW`, `DRAWN`, `LEFT` | what the opponent did / the draw was agreed / they disconnected |
| `ERR <text>`, `PING` | refusal; keep-alive |

The server only enforces turn order; each client validates the opponent's moves with its own move generator
and ends the game if one is illegal.
