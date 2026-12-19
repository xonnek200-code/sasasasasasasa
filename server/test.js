/* Protocol smoke test:  node server/test.js   (starts its own server on a random port) */
'use strict';
const net = require('net'), assert = require('assert'), { spawn } = require('child_process'), path = require('path');
const port = 20000 + Math.floor(Math.random() * 20000);
const srv = spawn('node', [path.join(__dirname, 'server.js'), String(port)], { env: { ...process.env, FIXED_COLORS: '1' } });
const client = (name) => new Promise((res) => {
  const s = net.connect(port, '127.0.0.1'), q = [], waiters = []; let buf = '';
  s.on('data', (d) => { buf += d; let i; while ((i = buf.indexOf('\n')) >= 0) { const l = buf.slice(0, i); buf = buf.slice(i + 1); const w = waiters.shift(); w ? w(l) : q.push(l); } });
  const c = { send: (l) => s.write(l + '\n'), next: () => new Promise((r) => (q.length ? r(q.shift()) : waiters.push(r))), close: () => s.destroy() };
  s.on('connect', () => { c.send('HELLO ' + name); res(c); });
});
(async () => {
  await new Promise((r) => setTimeout(r, 500));
  const a = await client('Ann'), b = await client('Ben'), c = await client('Cy');
  a.send('JOIN 4242'); assert.equal(await a.next(), 'WAIT 4242');
  c.send('JOIN 1111'); assert.equal(await c.next(), 'WAIT 1111');        // other room: must not pair with Ann
  b.send('JOIN 4242');
  assert.equal(await a.next(), 'START white Ben'); assert.equal(await b.next(), 'START black Ann');
  b.send('MOVE e7e5'); assert.match(await b.next(), /^ERR not your turn/);   // black cannot open
  a.send('MOVE zz'); assert.match(await a.next(), /^ERR bad move/);
  a.send('MOVE e2e4'); assert.equal(await b.next(), 'MOVE e2e4');
  b.send('MOVE e7e5'); assert.equal(await a.next(), 'MOVE e7e5');
  a.send('DRAW'); assert.equal(await b.next(), 'DRAW');
  b.send('DRAW'); assert.equal(await a.next(), 'DRAWN'); assert.equal(await b.next(), 'DRAWN');
  const d = await client('Dee'), e = await client('Eve');               // quick match
  d.send('JOIN -'); assert.equal(await d.next(), 'WAIT -');
  e.send('JOIN -'); assert.equal(await d.next(), 'START white Eve');
  assert.equal(await e.next(), 'START black Dee');
  d.send('MOVE g1f3'); assert.equal(await e.next(), 'MOVE g1f3');
  d.close(); assert.equal(await e.next(), 'LEFT');                       // disconnect is reported
  console.log('server protocol: all checks passed');
  srv.kill(); process.exit(0);
})().catch((err) => { console.error(err); srv.kill(); process.exit(1); });
