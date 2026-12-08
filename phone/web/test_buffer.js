// SPDX-License-Identifier: GPL-3.0-or-later
//
// buffer.js under node, on simulated clocks: no network, no timers.
//   node phone/web/test_buffer.js
'use strict';
const assert = require('assert');
const B = require('./buffer.js');

const BLOCK = 2048 / 48000;   // what the player schedules at once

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
        end += BLOCK - cut;
      }
      return this;
    },
    queued() { return end - (sent - 1) * BLOCK; },
  };
}
const seconds = s => Math.ceil(s / BLOCK);
const jitter = n => (n * 7919 % 100) / 100 * 0.06;   // 0 to 59 ms, repeatable

const near = (a, b) => assert.ok(Math.abs(a - b) < 1e-9, `${a} is not ${b}`);
const stall = (at, length) => n => (n >= at && n < at + 8 ? length - (n - at) * BLOCK : 0);

const tests = {
  a_clean_network_holds_the_safe_floor() {
    const p = phone('auto');
    near(p.state.target, B.LIMITS.floor);
    assert.ok(B.LIMITS.floor >= 0.18 && B.LIMITS.floor <= 0.25);
    p.play(seconds(4));
    assert.ok(p.state.settled);
    near(p.state.target, B.LIMITS.floor);
    p.play(seconds(600));
    near(p.state.target, B.LIMITS.floor);
    near(p.queued() - BLOCK, B.LIMITS.floor);
    assert.ok(p.acts.every(a => a.skip === 0 && a.pad === 0 && a.speed === undefined));
  },
  jitter_is_measured_into_the_delay_and_only_upwards() {
    const p = phone('auto').play(seconds(4), n => (n % 5 === 0 ? 0.18 : 0));
    assert.ok(p.state.target > 0.25 && p.state.target < 0.35, `target ${p.state.target}`);
  },
  the_fixed_choices() {
    assert.deepStrictEqual(B.FIXED, { low: 0.12, medium: 0.25, high: 0.5 });
    assert.strictEqual(B.LIMITS.max, 1);
  },
  large_device_buffers_raise_the_floor() {
    near(B.create('auto', 0.01).target, B.LIMITS.floor);
    near(B.create('low', 0.05).target, 0.2);
    near(B.create('auto', 0.5).target, B.LIMITS.max);
    near(B.create('auto', undefined).target, B.LIMITS.floor);
  },
  the_first_underrun_steps_up_and_it_never_comes_down() {
    const p = phone('auto').play(seconds(4));
    const held = p.state.target;
    p.play(seconds(3), stall(seconds(5), 0.3));
    near(p.state.target, held + B.LIMITS.step);
    p.play(seconds(120));
    near(p.state.target, held + B.LIMITS.step);
  },
  an_underrun_while_measuring_counts_too() {
    const p = phone('auto').play(seconds(2), stall(seconds(1), 0.3));
    assert.ok(p.state.target >= B.LIMITS.floor + B.LIMITS.step - 1e-9, `target ${p.state.target}`);
  },
  a_gap_the_reserve_covers_changes_nothing() {
    const p = phone('auto').play(seconds(4));
    p.play(seconds(4), stall(seconds(5), 0.15));
    near(p.state.target, B.LIMITS.floor);
    assert.strictEqual(p.acts.filter(a => a.restart).length, 1);
  },
  underruns_in_the_background_do_not_count() {
    const p = phone('low').play(seconds(1));
    p.play(seconds(4), stall(seconds(2), 0.4), true);
    near(p.state.target, B.FIXED.low);
  },
  repeated_underruns_stop_at_the_maximum() {
    const p = phone('low');
    p.play(seconds(120), n => (n % 100 < 60 ? 0 : 1.5));
    near(p.state.target, B.LIMITS.max);
  },
  a_long_silence_is_not_jitter() {
    const p = phone('auto').play(seconds(4));
    const from = seconds(5);
    p.play(seconds(3), n => (n >= from ? 3 : 0));
    near(p.state.target, B.LIMITS.floor);
  },
  a_modest_backlog_is_left_alone() {
    const state = B.create('medium');
    for (let n = 0; n < seconds(60); n++) {
      const act = B.arrive(state, { now: n * BLOCK, duration: BLOCK, queued: n ? 0.45 : 0 });
      assert.strictEqual(act.skip, 0);
    }
  },
  far_behind_for_a_while_is_cut_back_once() {
    const state = B.create('medium');
    const skips = [];
    let queued = 0.8;
    for (let n = 0; n < seconds(12); n++) {
      const act = B.arrive(state, { now: n * BLOCK, duration: BLOCK, queued: n ? queued : 0 });
      if (act.skip > 0) { skips.push(n * BLOCK); queued -= act.skip; }
    }
    assert.strictEqual(skips.length, 1);
    assert.ok(skips[0] >= B.LIMITS.window, `cut at ${skips[0]}`);
    near(queued, 0.25);
  },
  a_runaway_backlog_is_cut_at_once() {
    const state = B.create('medium');
    B.arrive(state, { now: 0, duration: BLOCK, queued: 0 });
    near(B.arrive(state, { now: BLOCK, duration: BLOCK, queued: 2 }).skip, 1.75);
  },
  a_lower_choice_takes_effect_at_once() {
    const act = B.arrive(B.create('low'), { now: 5, duration: BLOCK, queued: 0.5 });
    assert.ok(act.restart);
    near(act.skip, 0.38);
  },
  small_reads_are_gathered_into_blocks() {
    const state = B.batcher();
    const out = [];
    for (let n = 0; n < 24; n++) {
      const part = Float32Array.from({ length: 256 }, (_, i) => n * 256 + i);
      const block = B.batch(state, [part, part], B.LIMITS.block * 48000);
      if (block) out.push(block);
    }
    assert.deepStrictEqual(out.map(b => b[0].length), [2048, 2048, 2048]);
    out.flatMap(b => [...b[1]]).forEach((v, i) => assert.strictEqual(v, i));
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
  resample_between_rates_stays_continuous() {
    for (const ratio of [44100 / 48000, 48000 / 44100]) {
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
