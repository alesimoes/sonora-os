// SPDX-License-Identifier: GPL-3.0-or-later
//
// loudness.js against reference signals (EBU Tech 3341's sine cases: a stereo
// 1 kHz sine at N dBFS reads N LUFS).
//   node phone/web/test_loudness.js
'use strict';
const assert = require('assert');
const L = require('./loudness.js');

function sine(meter, rate, dbfs, seconds, integrate = true, chunk = 256) {
  const amplitude = Math.pow(10, dbfs / 20);
  const total = Math.round(rate * seconds);
  for (let done = 0; done < total; done += chunk) {
    const samples = Float32Array.from({ length: Math.min(chunk, total - done) },
      (_, i) => amplitude * Math.sin(2 * Math.PI * 997 * (done + i) / rate));
    L.push(meter, [samples, samples], integrate);
  }
}
const near = (value, wanted) => assert.ok(Math.abs(value - wanted) <= 0.1, `${value}, wanted ${wanted}`);

const tests = {
  coefficients_at_48k_are_the_standard_ones() {
    const [shelf, highpass] = L.kWeighting(48000);
    [1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585]
      .forEach((v, i) => assert.ok(Math.abs(shelf[i] - v) < 1e-6, `shelf ${i}`));
    [1, -2, 1, -1.99004745483398, 0.99007225036621]
      .forEach((v, i) => assert.ok(Math.abs(highpass[i] - v) < 1e-6, `highpass ${i}`));
  },
  a_minus_23_sine_reads_minus_23() {
    for (const rate of [44100, 48000, 96000]) {
      const m = L.create(rate);
      sine(m, rate, -23, 5);
      near(L.read(m).short, -23);
      near(L.read(m).integrated, -23);
      near(L.read(m).peak, -23);
    }
  },
  nothing_is_claimed_before_there_is_enough() {
    const m = L.create(48000);
    sine(m, 48000, -23, 0.3);
    assert.strictEqual(L.read(m).short, null);
    assert.strictEqual(L.read(m).integrated, null);
  },
  the_absolute_gate_ignores_silence() {
    const m = L.create(48000);
    sine(m, 48000, -23, 10);
    sine(m, 48000, -200, 10);
    near(L.read(m).integrated, -23);
  },
  the_relative_gate_ignores_the_quiet_part() {
    const m = L.create(48000);
    sine(m, 48000, -36, 10);
    sine(m, 48000, -23, 60);
    sine(m, 48000, -36, 10);
    near(L.read(m).integrated, -23);
  },
  a_stopped_transport_is_not_integrated() {
    const m = L.create(48000);
    sine(m, 48000, -23, 5);
    sine(m, 48000, -6, 5, false);
    near(L.read(m).integrated, -23);
    near(L.read(m).short, -6);
  },
  chunk_size_does_not_change_the_reading() {
    const a = L.create(48000), b = L.create(48000);
    sine(a, 48000, -18, 4, true, 256);
    sine(b, 48000, -18, 4, true, 1999);
    assert.ok(Math.abs(L.read(a).integrated - L.read(b).integrated) < 1e-6);
  },
  full_scale_is_clip_until_reset() {
    const m = L.create(48000);
    sine(m, 48000, -0.5, 1);
    assert.strictEqual(L.read(m).clipped, false);
    L.push(m, [Float32Array.of(1), Float32Array.of(0)], true);
    assert.strictEqual(L.read(m).clipped, true);
    assert.strictEqual(L.read(m).peak, 0);
    L.reset(m);
    assert.strictEqual(L.read(m).clipped, false);
    assert.strictEqual(L.read(m).peak, -Infinity);
    assert.strictEqual(L.read(m).integrated, null);
  },
};

for (const [name, run] of Object.entries(tests)) {
  run();
  console.log('ok ' + name);
}
