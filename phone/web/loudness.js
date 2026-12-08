// SPDX-License-Identifier: GPL-3.0-or-later
//
// ITU-R BS.1770 loudness and sample peak of the stream the phone receives
// (ADR-0361 section 8). No DOM: fed once per received sample, before any
// catch-up, resampling or the phone's volume. test_loudness.js runs it.
const SonoraLoudness = (() => {
  const SHORT = 30;          // 100 ms hops in the 3 s short-term window
  const MOMENT = 4;          // hops in a 400 ms gating block (75 % overlap)
  const GATE = -70;          // absolute gate, LUFS
  const BINS = 900;          // 0.1 LU from the gate to +20: bounded however long it runs

  const toLufs = energy => -0.691 + 10 * Math.log10(energy);

  // The two K-weighting stages, derived for any sample rate from the analogue
  // prototypes that give BS.1770's coefficients at 48 kHz.
  function kWeighting(rate) {
    let k = Math.tan(Math.PI * 1681.974450955533 / rate);
    let q = 0.7071752369554196;
    const vh = Math.pow(10, 3.999843853973347 / 20);
    const vb = Math.pow(vh, 0.4996667741545416);
    let a0 = 1 + k / q + k * k;
    const shelf = [(vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                   2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0];
    k = Math.tan(Math.PI * 38.13547087602444 / rate);
    q = 0.5003270373238773;
    a0 = 1 + k / q + k * k;
    const highpass = [1, -2, 1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0];
    return [shelf, highpass];
  }

  // Transposed direct form II; `z` holds the two delays and is updated.
  function filter(c, z, x) {
    const y = c[0] * x + z[0];
    z[0] = c[1] * x - c[3] * y + z[1];
    z[1] = c[2] * x - c[4] * y;
    return y;
  }

  const gate = () => ({ count: new Float64Array(BINS), energy: new Float64Array(BINS) });

  function create(rate) {
    return { stages: kWeighting(rate), hop: Math.round(rate / 10), filled: 0, sum: 0, hops: [], run: 0,
             delays: [[[0, 0], [0, 0]], [[0, 0], [0, 0]]], gate: gate(), peak: 0, clipped: false };
  }

  // The stream broke: what comes next is not continuous with what was heard,
  // so no window may span the two. The integrated reading is kept.
  function gap(meter) {
    meter.hops = [];
    meter.filled = 0;
    meter.sum = 0;
    meter.run = 0;
    meter.delays.forEach(channel => channel.forEach(z => z.fill(0)));
  }

  // The integrated reading, the held peak and CLIP start again.
  function reset(meter) {
    meter.gate = gate();
    meter.run = 0;
    meter.peak = 0;
    meter.clipped = false;
  }

  function closeHop(meter, integrate) {
    meter.hops.push(meter.sum / meter.hop);
    if (meter.hops.length > SHORT) meter.hops.shift();
    meter.sum = 0;
    meter.filled = 0;
    meter.run = integrate ? meter.run + 1 : 0;
    if (meter.run < MOMENT) return;
    const energy = mean(meter.hops.slice(-MOMENT));
    const loudness = toLufs(energy);
    if (!(loudness > GATE)) return;
    const bin = Math.min(BINS - 1, Math.floor((loudness - GATE) * 10));
    meter.gate.count[bin] += 1;
    meter.gate.energy[bin] += energy;
  }

  const mean = values => values.reduce((a, b) => a + b, 0) / values.length;

  // `channels` are Float32Arrays where 1.0 is 0 dBFS. `integrate`: only a
  // rolling transport counts towards the integrated reading.
  function push(meter, channels, integrate) {
    const [shelf, highpass] = meter.stages;
    for (let i = 0; i < channels[0].length; i++) {
      for (let c = 0; c < 2; c++) {
        const x = channels[c][i];
        const size = Math.abs(x);
        if (size > meter.peak) meter.peak = size;
        if (size >= 1) meter.clipped = true;
        const y = filter(highpass, meter.delays[c][1], filter(shelf, meter.delays[c][0], x));
        meter.sum += y * y;
      }
      if (++meter.filled === meter.hop) closeHop(meter, integrate);
    }
  }

  // BS.1770's two gates: -70 LUFS, then 10 LU under what passed it.
  function integrated(g) {
    const above = from => {
      let count = 0, energy = 0;
      for (let b = from; b < BINS; b++) { count += g.count[b]; energy += g.energy[b]; }
      return count ? energy / count : 0;
    };
    const first = above(0);
    if (!first) return null;
    const from = Math.max(0, Math.floor((toLufs(first) - 10 - GATE) * 10));
    return toLufs(above(from));
  }

  // null where there is not enough audio to say, -Infinity for digital silence.
  function read(meter) {
    return {
      short: meter.hops.length === SHORT ? toLufs(mean(meter.hops)) : null,
      integrated: integrated(meter.gate),
      peak: meter.peak > 0 ? 20 * Math.log10(meter.peak) : -Infinity,
      clipped: meter.clipped,
    };
  }

  return { create, push, read, reset, gap, kWeighting };
})();
if (typeof module !== 'undefined') module.exports = SonoraLoudness;
