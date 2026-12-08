// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real page in headless Chrome against a mock helper whose network
// misbehaves on purpose (ADR-0361 section 9). Not a ctest: it needs Chrome.
// Prints the page's own stats lines and, per condition, the underruns and
// silence it reported.
//   node --experimental-websocket phone/web/probe_chrome.js [seconds] [chrome]
'use strict';
const http = require('http');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { spawn } = require('child_process');

const SECONDS = Number(process.argv[2]) || 40;
const CHROME = process.argv[3] || 'google-chrome';
const TOKEN = '00112233445566778899aabbccddeeff';
const RATE = 48000, BLOCK = 256;
const CONDITIONS = {
  clean: {},
  jitter: { jitter: 0.03, rto: 0.02 },            // 0-30 ms, 2 % of blocks held ~220 ms
  stalls: { stallEvery: 10, stall: 0.5 },          // 500 ms of nothing every 10 s
  drift: { drift: 5e-4 },                          // the computer's clock 500 ppm fast
};

function page() {
  const read = name => fs.readFileSync(path.join(__dirname, name), 'utf8');
  const script = ['buffer.js', 'loudness.js', 'player.js', 'link.js', 'page.js'].map(read).join('');
  return read('page.html').replace('/*PHONE_SCRIPT*/', () => script);
}

// The helper's stream, sent on a schedule the condition bends.
function stream(res, c) {
  res.writeHead(200, { 'Content-Type': 'application/octet-stream', 'X-Sample-Rate': String(RATE) });
  const start = process.hrtime.bigint();
  let sent = 0, phase = 0, hold = 0;
  const random = (s => () => (s = (s * 16807) % 2147483647) / 2147483647)(11);
  const tick = setInterval(() => {
    const t = Number(process.hrtime.bigint() - start) / 1e9;
    if (c.stallEvery && t > c.stallEvery && t % c.stallEvery < c.stall) return;
    if (t < hold) return;
    if (c.rto && random() < c.rto / 10) { hold = t + 0.22; return; }
    if (c.jitter && random() < 0.3) return;   // late by a tick or more
    const due = Math.floor(t * RATE * (1 + (c.drift || 0)) / BLOCK);
    if (due <= sent) return;
    const bytes = Buffer.alloc((due - sent) * BLOCK * 4);
    for (let f = 0; f < (due - sent) * BLOCK; f++) {
      const v = Math.round(Math.sin(2 * Math.PI * 440 * phase++ / RATE) * 8000);
      bytes.writeInt16LE(v, f * 4);
      bytes.writeInt16LE(v, f * 4 + 2);
    }
    sent = due;
    res.write(bytes);
  }, c.jitter ? 1 + Math.floor(c.jitter * 1000 / 3) : 5);
  res.on('close', () => clearInterval(tick));
}

function helper(condition, stats) {
  const html = page();
  return http.createServer((req, res) => {
    const rest = req.url.slice(TOKEN.length + 1);
    if (!req.url.startsWith('/' + TOKEN)) { res.writeHead(404); return res.end(); }
    if (rest === '' || rest === '/') { res.writeHead(200, { 'Content-Type': 'text/html' }); return res.end(html); }
    if (rest === '/state') { res.writeHead(200); return res.end('rolling 0 48000 1'); }
    if (rest === '/pcm') return stream(res, condition);
    if (rest === '/stats' && req.method === 'POST') {
      let body = '';
      req.on('data', d => { body += d; });
      req.on('end', () => { stats.push(body); res.writeHead(200); res.end('ok'); });
      return;
    }
    res.writeHead(404);
    res.end();
  });
}

async function cdp(port) {
  for (let i = 0; i < 50; i++) {
    try {
      const list = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
      const target = list.find(t => t.type === 'page');
      if (target) return target.webSocketDebuggerUrl;
    } catch (error) { /* not up yet */ }
    await new Promise(r => setTimeout(r, 200));
  }
  throw new Error('Chrome did not start');
}

async function probe(name, condition) {
  const stats = [];
  const server = helper(condition, stats);
  await new Promise(r => server.listen(0, '127.0.0.1', r));
  const url = `http://127.0.0.1:${server.address().port}/${TOKEN}`;
  const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'sonora-probe-'));
  const port = 9300 + Math.floor(Math.random() * 500);
  const chrome = spawn(CHROME, ['--headless=new', `--remote-debugging-port=${port}`, `--user-data-dir=${profile}`,
    '--autoplay-policy=no-user-gesture-required', '--no-first-run', '--mute-audio', url], { stdio: 'ignore' });
  try {
    const ws = new WebSocket(await cdp(port));
    await new Promise(r => ws.addEventListener('open', r));
    let id = 0;
    const evaluate = expression => ws.send(JSON.stringify({ id: ++id, method: 'Runtime.evaluate', params: { expression } }));
    await new Promise(r => setTimeout(r, 1500));
    evaluate("document.getElementById('sound').click()");
    await new Promise(r => setTimeout(r, SECONDS * 1000));
    ws.close();
  } finally {
    chrome.kill('SIGKILL');
    server.close();
    server.closeAllConnections();
    fs.rmSync(profile, { recursive: true, force: true });
  }
  const last = stats[stats.length - 1] || '';
  const field = key => (last.match(new RegExp(key + '=(\\S+)')) || [])[1];
  console.log(`${name}: reports=${stats.length} underruns=${field('underruns')} silent_ms=${field('silent_ms')}` +
              ` trims=${field('trims')} target_ms=${field('target_ms')} state=${field('state')}`);
  for (const line of stats) console.log('  ' + line.replace(/ ua=.*/, ''));
  return Number(field('underruns')) || 0;
}

(async () => {
  let underruns = 0;
  for (const [name, condition] of Object.entries(CONDITIONS)) underruns += await probe(name, condition);
  process.exit(underruns ? 1 : 0);
})();
