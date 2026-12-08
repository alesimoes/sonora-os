// SPDX-License-Identifier: GPL-3.0-or-later
//
// buffer.js under node, on simulated clocks: no network, no timers. The
// network writes 256-frame blocks when they "arrive"; the audio callback pulls
// 4096 frames on the phone's own clock.
//   node phone/web/test_buffer.js
'use strict';
const assert = require('assert');
const B = require('./buffer.js');

const BLOCK = 256, PULL = 4096;

// Runs `seconds` of a stream. `late(n, t)` is block n's extra network delay;
// `drift` is how much faster the computer's clock runs than the phone's.
function run({ mode = 'auto', seconds = 60, streamRate = 48000, contextRate = 48000, drift = 0,
               late = () => 0, signal = () => 0.5, reader = null }) {
  const r = reader || B.create(mode, streamRate, contextRate);
  const blocks = Math.floor(seconds * (1 + Math.abs(drift)) * streamRate / BLOCK) + 1;
  const pulls = Math.floor(seconds * contextRate / PULL);
  const outL = new Float32Array(PULL), outR = new Float32Array(PULL);
  const trace = [];   // per pull: frames of silence in it
  let n = 0, k = 0, arrived = 0, frame = 0;
  const arrival = i => {
    const sent = i * BLOCK / (streamRate * (1 + drift));
    arrived = Math.max(arrived, sent + late(i, sent));   // TCP keeps the order
    return arrived;
  };
  let next = blocks > 0 ? arrival(0) : Infinity;
  while (k < pulls) {
    const due = k * PULL / contextRate;
    if (next <= due) {
      const l = new Float32Array(BLOCK), rr = new Float32Array(BLOCK);
      for (let i = 0; i < BLOCK; i++) { l[i] = signal(frame + i, streamRate); rr[i] = l[i]; }
      frame += BLOCK;
      B.write(r, [l, rr]);
      n++;
      next = n < blocks ? arrival(n) : Infinity;
      continue;
    }
    const silent = r.silent;
    B.pull(r, outL, outR);
    trace.push({ silent: r.silent - silent, out: Float32Array.from(outL), reserve: B.reserve(r) });
    k++;
  }
  return { r, trace };
}

const rnd = seed => () => (seed = (seed * 16807) % 2147483647) / 2147483647;
// Wi-Fi as measured on the owner's network: a few ms of jitter, 2 % of
// blocks held for a ~220 ms retransmission timeout.
function wifi(seed = 7) {
  const random = rnd(seed);
  let hold = 0;
  return (i, t) => {
    if (t < hold) return hold - t;
    if (random() < 0.02 / 10) hold = t + 0.22 + random() * 0.05;
    return random() * 0.02;
  };
}
const stalls = (every, length) => (i, t) => {
  const into = t % every;
  return t > every && into < length ? length - into : 0;
};

const tests = {
  a_clean_stream_plays_without_a_gap_at_the_reserve() {
    const { r, trace } = run({ seconds: 300 });
    assert.strictEqual(r.underruns, 0);
    assert.strictEqual(r.trims, 0);
    assert.ok(Math.abs(B.reserve(r) - 1) < 0.1, `reserve ${B.reserve(r)}`);
    assert.ok(trace.slice(20).every(p => p.silent === 0));
  },
  nothing_plays_before_the_reserve_is_full() {
    const { r, trace } = run({ seconds: 3 });
    const first = trace.findIndex(p => p.out.some(v => v !== 0));
    assert.ok(first * PULL / 48000 >= 0.95, `played at ${first * PULL / 48000}`);
    assert.strictEqual(r.silent, 0, 'the first fill is not an inserted silence');
  },
  wifi_jitter_and_retransmissions_never_underrun() {
    const { r } = run({ seconds: 600, late: wifi() });
    assert.strictEqual(r.underruns, 0);
    assert.strictEqual(r.silent, 0);
  },
  half_second_stalls_never_underrun() {
    const { r } = run({ seconds: 300, late: stalls(10, 0.5) });
    assert.strictEqual(r.underruns, 0);
    assert.strictEqual(r.trims, 0, 'the burst after a stall is the reserve coming back, not a backlog');
  },
  clock_drift_is_followed_by_rate_not_by_cuts() {
    for (const drift of [5e-4, -5e-4]) {
      const { r } = run({ seconds: 900, drift, contextRate: 44100 });
      assert.strictEqual(r.underruns, 0, `drift ${drift}`);
      assert.strictEqual(r.trims, 0, `drift ${drift}`);
      assert.ok(Math.abs(r.level - r.target) < 0.05, `drift ${drift}: level ${r.level}`);
      assert.ok(Math.abs(r.corr) <= B.LIMITS.correction);
    }
  },
  an_underrun_refills_before_playing_and_grows_the_reserve() {
    const { r, trace } = run({ seconds: 40, late: (i, t) => (t > 10 && t < 12.5 ? 12.5 - t : 0) });
    assert.strictEqual(r.underruns, 1);
    near(r.target, B.MODES.auto + B.LIMITS.grow);
    // One silence, as long as the refill, then sound again: never a drip.
    const silentPulls = trace.map(p => p.silent > 0);
    const runs = silentPulls.reduce((acc, s, i) => acc + (s && !silentPulls[i - 1] ? 1 : 0), 0);
    assert.strictEqual(runs, 1);
    assert.ok(r.silent / 48000 > 1.4, `silence ${r.silent / 48000}`);
    assert.ok(trace.slice(-20).every(p => p.silent === 0));
  },
  automatic_grows_to_its_limit_only() {
    const late = (i, t) => (t > 5 && t % 10 < 4 ? 10 - t % 10 : 0);
    const { r } = run({ seconds: 120, late });
    assert.strictEqual(r.target, B.LIMITS.max);
    assert.ok(B.LIMITS.max >= 2 && B.LIMITS.max <= 3);
  },
  a_fixed_choice_does_not_grow() {
    const { r } = run({ mode: 'high', seconds: 40, late: (i, t) => (t > 10 && t < 13 ? 13 - t : 0) });
    assert.strictEqual(r.underruns, 1);
    assert.strictEqual(r.target, B.MODES.high);
    assert.ok(B.MODES.low >= 0.4 && B.MODES.high >= 2);
  },
  underrun_edges_are_faded() {
    const { trace } = run({ seconds: 20, signal: () => 1, late: (i, t) => (t > 8 && t < 10.5 ? 10.5 - t : 0) });
    const all = Float32Array.from(trace.flatMap(p => Array.from(p.out)));
    let jumps = 0;
    for (let i = 1; i < all.length; i++) if (Math.abs(all[i] - all[i - 1]) > 0.05) jumps++;
    assert.strictEqual(jumps, 0, 'a step at an edge is a click');
  },
  the_rate_conversion_has_no_seams() {
    const sine = (f, rate) => Math.sin(2 * Math.PI * 1000 * f / rate) * 0.5;
    const { trace } = run({ seconds: 10, contextRate: 44100, signal: sine, late: wifi(3) });
    const all = trace.slice(15).flatMap(p => Array.from(p.out));
    const most = 2 * Math.PI * 1000 / 44100 * 0.5 * 1.05;
    for (let i = 1; i < all.length; i++) assert.ok(Math.abs(all[i] - all[i - 1]) <= most, `step at ${i}`);
  },
  a_long_stall_backlog_is_cut_to_the_reserve() {
    // A stall that TCP later delivers all at once: the page is far behind.
    const { r } = run({ seconds: 40, late: (i, t) => (t > 10 && t < 16 ? 16 - t : 0) });
    assert.ok(B.reserve(r) < r.target + 0.3, `reserve ${B.reserve(r)}`);
  },
  a_lower_choice_takes_effect_at_once() {
    const r = B.create('high', 48000, 48000);
    run({ seconds: 10, reader: r });
    assert.ok(B.reserve(r) > 1.8);
    B.setMode(r, 'low');
    B.pull(r, new Float32Array(PULL), new Float32Array(PULL));
    assert.ok(B.reserve(r) < 0.6, `reserve ${B.reserve(r)}`);
    assert.strictEqual(r.underruns, 0);
  },
  a_new_connection_keeps_what_was_learnt() {
    const { r } = run({ seconds: 30, late: (i, t) => (t > 10 && t < 12.5 ? 12.5 - t : 0) });
    const learnt = r.target;
    const again = B.restart(r, 48000);
    assert.strictEqual(again.target, learnt);
    assert.strictEqual(B.reserve(again), 0);
    assert.strictEqual(again.playing, false);
  },
  the_report_resets_its_window() {
    const { r } = run({ seconds: 5 });
    const first = B.report(r);
    assert.ok(first.low !== null && first.high >= first.low);
    const second = B.report(r);
    assert.strictEqual(second.low, null);
  },
};

function near(a, b) { assert.ok(Math.abs(a - b) < 1e-9, `${a} is not ${b}`); }

let failed = 0;
for (const [name, test] of Object.entries(tests)) {
  try { test(); console.log('ok', name); } catch (error) { failed++; console.log('FAIL', name, error.message); }
}
process.exit(failed ? 1 : 0);
