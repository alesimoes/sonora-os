// SPDX-License-Identifier: GPL-3.0-or-later
//
// link.js under node, with a hand-driven fetch and timers.
//   node phone/web/test_link.js
'use strict';
const assert = require('assert');
const SonoraLink = require('./link.js');

const turn = () => new Promise(resolve => setImmediate(resolve));

function rig() {
  const requests = [], timers = new Set(), told = [];
  const link = SonoraLink({
    base: '/tok',
    fetch: (url, options) => new Promise((resolve, reject) => {
      options.signal.addEventListener('abort', () => reject(new Error('aborted')));
      requests.push({
        url, options,
        reply: (line, status = 200) => resolve({ status, ok: status === 200, text: async () => line }),
      });
    }),
    after: (ms, run) => { const timer = { ms, run }; timers.add(timer); return timer; },
    cancel: timer => timers.delete(timer),
    onReply: line => told.push(line),
    onLost: () => told.push('lost'),
    onExpired: () => told.push('expired'),
  });
  return { link, requests, told, timers, timeout: () => [...timers].forEach(t => t.run()) };
}

const tests = {
  async only_one_poll_is_in_flight() {
    const r = rig();
    r.link.poll();
    r.link.poll();
    r.link.poll();
    assert.strictEqual(r.requests.length, 1);
    r.requests[0].reply('stopped 0 48000 1\n');
    await turn();
    assert.deepStrictEqual(r.told, ['stopped 0 48000 1']);
    assert.strictEqual(r.timers.size, 0);
    r.link.poll();
    assert.strictEqual(r.requests.length, 2);
  },
  async a_hung_poll_is_aborted_and_the_next_one_goes() {
    const r = rig();
    r.link.poll();
    r.timeout();
    await turn();
    assert.deepStrictEqual(r.told, ['lost']);
    r.link.poll();
    assert.strictEqual(r.requests.length, 2);
  },
  async a_poll_overtaken_by_a_press_is_ignored() {
    const r = rig();
    r.link.poll();
    r.link.command('/stop');
    assert.strictEqual(r.requests[1].url, '/tok/stop');
    assert.strictEqual(r.requests[1].options.method, 'POST');
    assert.strictEqual(r.requests[1].options.headers['X-Sonora'], '1');
    r.requests[1].reply('stopped 5 48000 1');
    await turn();
    r.requests[0].reply('rolling 4 48000 1');
    await turn();
    assert.deepStrictEqual(r.told, ['stopped 5 48000 1']);
  },
  async an_expired_address_is_asked_no_more() {
    const r = rig();
    r.link.poll();
    r.requests[0].reply('', 404);
    await turn();
    r.link.poll();
    r.link.command('/play');
    assert.strictEqual(r.requests.length, 1);
    assert.deepStrictEqual(r.told, ['expired']);
  },
  async stopped_from_outside_says_nothing_more() {
    const r = rig();
    r.link.poll();
    r.link.stop();
    r.requests[0].reply('rolling 1 48000 1');
    await turn();
    r.link.poll();
    assert.strictEqual(r.requests.length, 1);
    assert.deepStrictEqual(r.told, []);
  },
};

(async () => {
  for (const [name, run] of Object.entries(tests)) {
    await run();
    console.log('ok ' + name);
  }
})().catch(error => { console.error(error); process.exit(1); });
