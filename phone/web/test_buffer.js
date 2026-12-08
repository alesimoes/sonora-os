// SPDX-License-Identifier: GPL-3.0-or-later
//
// buffer.js under node, on simulated clocks: no network, no timers.
//   node phone/web/test_buffer.js
'use strict';
const assert = require('assert');
const B = require('./buffer.js');

const BLOCK = 256 / 48000;

// A phone: audio is queued until `end`; arrivals are given by their lateness.
function phone(mode) {
  const state = B.create(mode);
  let sent = 0, end = 0, pending = 0;
  return {
    state,
    acts: [],
    play(count, late = () => 0, hidden = false) {
      for (let n = 0; n < count; n++) {
        const now = sent * BLOCK + late(sent);
        sent++;
        const act = B.arrive(state, { now, duration: BLOCK, queued: end - now, pending, hidden });
        this.acts.push(act);
        if (act.restart) { end = Math.max(end, now + state.target); pending = 0; }
        end += act.pad;
        pending += act.skip;
        const cut = Math.min(pending, BLOCK);
        pending -= cut;
        end += (BLOCK - cut) / act.speed;
      }
      return this;
    },
    queued() { return end - (sent - 1) * BLOCK; },
  };
}
const seconds = s => Math.ceil(s / BLOCK);
const jitter = n => (n * 7919 % 100) / 100 * 0.06;   // 0 to 59 ms, repeatable

const tests = {
  a_clean_network_settles_low_and_holds() {
    const p = phone('auto');
    assert.strictEqual(p.state.target, 0.08);
    p.play(seconds(4));
    assert.ok(p.state.settled);
    assert.strictEqual(p.state.target, B.LIMITS.min);
    const held = p.state.target;
    p.play(seconds(60));
    assert.strictEqual(p.state.target, held);
    assert.ok(Math.abs(p.queued() - held) < 0.025, `queued ${p.queued()}`);
  },
  jitter_is_measured_into_the_delay() {
    const p = phone('auto').play(seconds(4), jitter);
    assert.ok(p.state.target > 0.075 && p.state.target < 0.1, `target ${p.state.target}`);
  },
  one_underrun_holds_two_step_up_and_it_never_comes_down() {
    const p = phone('auto').play(seconds(4));
    const held = p.state.target;
    const stall = (at, length) => n => (n >= at && n < at + 40 ? length : 0);
    let at = seconds(5);
    p.play(seconds(3), stall(at, 0.15));
    assert.strictEqual(p.state.target, held);
    at = seconds(10);
    p.play(seconds(5), stall(at, 0.15));
    assert.ok(Math.abs(p.state.target - (held + B.LIMITS.step)) < 1e-9, `target ${p.state.target}`);
    p.play(seconds(120));
    assert.ok(Math.abs(p.state.target - (held + B.LIMITS.step)) < 1e-9);
  },
  underruns_far_apart_or_in_the_background_do_not_count() {
    const p = phone('low').play(seconds(1));
    const every = at => n => (n >= at && n < at + 20 ? 0.2 : 0);
    p.play(seconds(40), every(seconds(2)));
    p.play(seconds(40), every(seconds(45)));
    assert.strictEqual(p.state.target, B.FIXED.low);
    p.play(seconds(4), every(seconds(82)), true);
    p.play(seconds(4), every(seconds(86)), true);
    assert.strictEqual(p.state.target, B.FIXED.low);
  },
  a_fixed_choice_steps_up_too_and_stops_at_the_maximum() {
    const p = phone('low');
    assert.strictEqual(p.state.target, 0.06);
    p.play(seconds(60), n => (n % 200 < 150 ? 0 : 0.7));
    assert.strictEqual(p.state.target, B.LIMITS.max);
  },
  a_long_silence_is_not_jitter() {
    const p = phone('auto').play(seconds(4));
    const held = p.state.target;
    const from = seconds(5);
    p.play(seconds(3), n => (n >= from ? 2 : 0));
    p.play(seconds(3), () => 4);
    assert.strictEqual(p.state.target, held);
  },
  a_burst_is_cut_back_not_accumulated() {
    const p = phone('auto').play(seconds(4));
    const from = seconds(5);
    // 0.6 s arrives all at once.
    p.play(seconds(4), n => (n >= from && n < from + seconds(0.6) ? (from + seconds(0.6) - n) * BLOCK : 0));
    assert.ok(p.acts.some(a => a.skip > 0));
    p.play(seconds(60));
    assert.ok(p.queued() < p.state.target + 0.03, `queued ${p.queued()}`);
  },
  small_excess_is_walked_back_by_speed() {
    const state = B.create('medium');
    let act;
    for (let n = 0; n < seconds(2.5); n++) {
      act = B.arrive(state, { now: n * BLOCK, duration: BLOCK, queued: n ? 0.16 : 0 });
      assert.strictEqual(act.skip, 0);
    }
    assert.strictEqual(act.speed, 1 + B.LIMITS.speed);
  },
  resample_at_one_is_exact_and_seamless() {
    const state = B.resampler();
    const out = [];
    for (let chunk = 0; chunk < 4; chunk++) {
      const samples = Float32Array.from({ length: 256 }, (_, i) => (chunk * 256 + i) / 4096);
      out.push(...B.resample(state, [samples, samples], 1)[0]);
    }
    assert.strictEqual(out.length, 1023);
    out.forEach((v, i) => assert.strictEqual(v, i / 4096));
  },
  resample_changed_speed_stays_continuous() {
    for (const ratio of [1.005, 0.995, 48000 / 44100]) {
      const state = B.resampler();
      const out = [];
      for (let chunk = 0; chunk < 40; chunk++) {
        const ramp = Float32Array.from({ length: 256 }, (_, i) => (chunk * 256 + i) / 20000);
        out.push(...B.resample(state, [ramp, ramp], ratio)[0]);
      }
      assert.ok(Math.abs(out.length - 40 * 256 / ratio) <= 2);
      for (let i = 1; i < out.length; i++) assert.ok(Math.abs(out[i] - out[i - 1] - ratio / 20000) < 1e-5);
    }
  },
  splice_removes_the_asked_frames_without_a_step() {
    const cut = B.splicer();
    cut.drop = 1000;
    const wave = from => Float32Array.from({ length: 256 }, (_, i) => Math.sin((from + i) / 40));
    const out = [];
    let previous = wave(0)[0];
    for (let chunk = 0; chunk < 8; chunk++) out.push(...B.splice(cut, [wave(chunk * 256), wave(chunk * 256)])[0]);
    assert.strictEqual(out.length, 8 * 256 - 1000);
    for (const v of out) {
      assert.ok(Math.abs(v - previous) < 0.05, 'a click');
      previous = v;
    }
  },
};

for (const [name, run] of Object.entries(tests)) {
  run();
  console.log('ok ' + name);
}
