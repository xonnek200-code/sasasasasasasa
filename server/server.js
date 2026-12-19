#!/usr/bin/env node
/* Wii Croissant game server - plain TCP, one text line per message, no dependencies.
 *
 *   node server/server.js [port]          (default 7777)
 *
 * Wii Croissant (Wii or the PC test build) connects, says who it is, and is paired with an opponent:
 *   client -> server                       server -> client
 *   HELLO <name>                           WAIT <room>                 waiting for an opponent
 *   JOIN <room>|-                          START <white|black> <name>  game on; you play that colour
 *   MOVE <uci>   e.g. MOVE e2e4, e7e8q     MOVE <uci>                  the opponent moved
 *   RESIGN                                 RESIGN                      the opponent resigned
 *   DRAW         offer / accept            DRAW                        the opponent offers a draw
 *   PONG         (reply to PING)           DRAWN                       a draw was agreed
 *                                          LEFT                        the opponent disconnected
 *                                          ERR <text>                  something was refused
 *                                          PING                        keep-alive, answer with PONG
 * `JOIN -` is quick match (first two waiting players are paired); `JOIN 1234` pairs the two players that use
 * the same room number.  The server only checks whose turn it is; the clients check that moves are legal.
 */
'use strict';
const net = require('net');
const PORT = parseInt(process.argv[2] || process.env.PORT || '7777', 10);
const IDLE_MS = 60000;

let nextId = 1;
const rooms = new Map();            // code -> waiting player
let quick = null;                   // waiting quick-match player

const log = (...a) => console.log(new Date().toISOString().slice(11, 19), ...a);
const clean = (s, n) => String(s || '').replace(/[^\w.\-]/g, '_').slice(0, n);

function send(p, line) { if (p.sock && !p.sock.destroyed) p.sock.write(line + '\n'); }

function startGame(a, b, room) {
  const aWhite = process.env.FIXED_COLORS ? true : Math.random() < 0.5;   // FIXED_COLORS=1: first player is white (tests)
  const white = aWhite ? a : b, black = aWhite ? b : a;
  const g = { white, black, plies: 0, over: false, drawBy: null, room };
  a.game = b.game = g; a.opp = b; b.opp = a;
  a.colour = aWhite ? 'white' : 'black'; b.colour = aWhite ? 'black' : 'white';
  send(white, `START white ${black.name}`);
  send(black, `START black ${white.name}`);
  log(`game: ${white.name} (white) vs ${black.name} (black)${room === '-' ? '' : ' room ' + room}`);
}

function leave(p) {
  if (quick === p) quick = null;
  for (const [k, v] of rooms) if (v === p) rooms.delete(k);
  if (p.opp && p.game && !p.game.over) { send(p.opp, 'LEFT'); log(`${p.name} left a game`); }
  if (p.opp) { p.opp.opp = null; }
}

function handle(p, line) {
  const sp = line.indexOf(' ');
  const cmd = (sp < 0 ? line : line.slice(0, sp)).toUpperCase();
  const arg = sp < 0 ? '' : line.slice(sp + 1).trim();
  p.last = Date.now();
  switch (cmd) {
    case 'HELLO': p.name = clean(arg, 16) || `Player${p.id}`; break;
    case 'PONG': break;
    case 'JOIN': {
      if (p.game || p.waiting) return send(p, 'ERR already joined');
      const room = clean(arg, 12) || '-';
      log(`join #${p.id} ${p.name} room ${room}`);
      p.waiting = true;
      if (room === '-') {
        if (quick && quick !== p) { const o = quick; quick = null; o.waiting = p.waiting = false; startGame(o, p, '-'); }
        else { quick = p; send(p, 'WAIT -'); }
      } else {
        const o = rooms.get(room);
        if (o && o !== p) { rooms.delete(room); o.waiting = p.waiting = false; startGame(o, p, room); }
        else { rooms.set(room, p); send(p, `WAIT ${room}`); }
      }
      break;
    }
    case 'MOVE': {
      const g = p.game; if (!g || g.over || !p.opp) return send(p, 'ERR no game');
      const myTurn = (g.plies % 2 === 0) === (p.colour === 'white');
      if (!myTurn) return send(p, 'ERR not your turn');
      if (!/^[a-h][1-8][a-h][1-8][qrbn]?$/.test(arg)) return send(p, 'ERR bad move');
      g.plies++; g.drawBy = null; send(p.opp, `MOVE ${arg}`);
      break;
    }
    case 'RESIGN': {
      const g = p.game; if (!g || g.over || !p.opp) return;
      g.over = true; send(p.opp, 'RESIGN'); log(`${p.name} resigned`);
      break;
    }
    case 'DRAW': {
      const g = p.game; if (!g || g.over || !p.opp) return;
      if (g.drawBy && g.drawBy !== p) { g.over = true; send(p, 'DRAWN'); send(p.opp, 'DRAWN'); log('draw agreed'); }
      else { g.drawBy = p; send(p.opp, 'DRAW'); }
      break;
    }
    default: send(p, 'ERR unknown command');
  }
}

const server = net.createServer((sock) => {
  sock.setNoDelay(true);
  const p = { id: nextId++, sock, name: null, last: Date.now(), game: null, opp: null, waiting: false, colour: null };
  p.name = `Player${p.id}`;
  log(`connect #${p.id} ${sock.remoteAddress}`);
  let buf = '';
  sock.on('data', (d) => {
    buf += d.toString('utf8');
    if (buf.length > 4096) return sock.destroy();
    let i;
    while ((i = buf.indexOf('\n')) >= 0) { const line = buf.slice(0, i).replace(/\r$/, ''); buf = buf.slice(i + 1); if (line) handle(p, line); }
  });
  const bye = () => { if (p.gone) return; p.gone = true; leave(p); log(`disconnect #${p.id} ${p.name}`); };
  sock.on('close', bye); sock.on('error', bye);
  p.timer = setInterval(() => {
    if (Date.now() - p.last > IDLE_MS) return sock.destroy();
    send(p, 'PING');
  }, 15000);
  sock.on('close', () => clearInterval(p.timer));
});

server.listen(PORT, '0.0.0.0', () => log(`Wii Croissant server listening on :${PORT}`));
