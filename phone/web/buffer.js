// SPDX-License-Identifier: GPL-3.0-or-later
//
// The phone page's jitter buffer (ADR-0361 section 8). No DOM and no Web
// Audio: arrivals go in, what to do with the schedule comes out. Times are in
// seconds. Compiled into the page; test_buffer.js runs it under node.
//
// The delay is calculated, then held: the first seconds measure how late the
// network delivers, and after that the value only moves up, when the sound
// broke twice in a short while. A new connection measures again.
const SonoraBuffer = (() => {
  const LIMITS = {
    start: 0.08,        // held while measuring
    min: 0.05, max: 0.5,
    margin: 0.02,
    step: 0.04,
    measure: 3,         // seconds of arrivals
    samples: 30,
    interruption: 1,    // a silence this long is not jitter
    repeat: 30,         // two underruns inside this step the delay up
    window: 2,          // how often the held delay is checked against reality
    slack: 0.02,
    walk: 0.05,         // behind by more than this: cut, with a crossfade
    excess: 0.2,        // and by this much, without waiting for the window
    speed: 0.005,
  };
  const FIXED = { low: 0.06, medium: 0.12, high: 0.25 };

  const percentile = (values, p) => {
    const sorted = values.slice().sort((a, b) => a - b);
    return sorted[Math.min(sorted.length - 1, Math.floor(p * sorted.length))];
  };
  const clamp = value => Math.min(LIMITS.max, Math.max(LIMITS.min, value));

  function create(mode) {
    const fixed = FIXED[mode];
    return { target: fixed || LIMITS.start, settled: Boolean(fixed), lastAt: null, since: 0, media: 0,
             offsets: [], durations: [], underruns: [], peak: -1, peakSince: 0, speed: 1 };
  }

  function computed(state) {
    const earliest = Math.min.apply(null, state.offsets);
    const late = percentile(state.offsets.map(o => o - earliest), 0.99);
    return clamp(late + percentile(state.durations, 0.95) + LIMITS.margin);
  }

  function watch(state, now) {
    state.peak = -1;
    state.peakSince = now;
  }

  function restartMeasure(state, now) {
    state.since = now;
    state.media = 0;
    state.offsets = [];
    state.durations = [];
  }

  function underrun(state, now) {
    state.underruns = state.underruns.filter(at => now - at < LIMITS.repeat).concat(now);
    if (state.underruns.length < 2) return;
    state.target = Math.min(LIMITS.max, state.target + LIMITS.step);
    state.underruns = [];
  }

  // The measurement is over: take the value, and move the schedule to it once.
  function settle(state, now, act) {
    state.target = computed(state);
    state.settled = true;
    const error = state.peak < 0 ? 0 : state.peak - state.target;
    if (error < -LIMITS.slack) act.pad = -error;
    else if (error > 0.01) act.skip = error;
    watch(state, now);
  }

  // Holds the delay against clock drift and the leftovers of a stall: the best
  // arrival of each window should find `target` still queued.
  function hold(state, now, queued, act) {
    state.peak = Math.max(state.peak, queued);
    const far = queued - state.target > LIMITS.excess;
    if (!far && now - state.peakSince < LIMITS.window) return;
    const error = (far ? queued : state.peak) - state.target;
    state.speed = 1;
    if (error > LIMITS.walk) act.skip = error;
    else if (error > LIMITS.slack) state.speed = 1 + LIMITS.speed;
    else if (error < -LIMITS.slack) state.speed = 1 - LIMITS.speed;
    watch(state, now);
  }

  // One read off the network. `queued` is the audio still scheduled before it,
  // `pending` what an earlier skip has yet to remove, `hidden` a page in the
  // background (its timers are throttled, so its gaps say nothing).
  function arrive(state, { now, duration, queued, pending = 0, hidden = false }) {
    const act = { restart: false, pad: 0, skip: 0, speed: 1 };
    const interrupted = state.lastAt === null || now - state.lastAt > LIMITS.interruption;
    state.lastAt = now;
    if (interrupted && !state.settled) restartMeasure(state, now);
    state.media += duration;
    if (!state.settled) {
      state.offsets.push(now - state.media);
      state.durations.push(duration);
    }
    if (interrupted || queued <= 0) {
      if (!interrupted && state.settled && !hidden) underrun(state, now);
      act.restart = true;
      state.speed = 1;
      watch(state, now);
    }
    if (!state.settled) {
      if (!act.restart) state.peak = Math.max(state.peak, queued);
      if (now - state.since >= LIMITS.measure && state.offsets.length >= LIMITS.samples) settle(state, now, act);
    } else if (!act.restart) {
      hold(state, now, queued - pending, act);
    }
    act.speed = state.speed;
    return act;
  }

  const FADE = 192;   // frames, 4 ms at 48 kHz

  const splicer = () => ({ drop: 0, tail: null });

  // Removes `drop` frames from the stream, fading from what would have played
  // into what plays instead, so a catch-up does not click.
  function splice(cut, channels) {
    const length = channels[0].length;
    if (cut.drop <= 0) return channels;
    if (!cut.tail) cut.tail = channels.map(c => c.slice(0, FADE));
    if (cut.drop >= length) {
      cut.drop -= length;
      return channels.map(c => c.slice(0, 0));
    }
    const out = channels.map(c => c.slice(cut.drop));
    const fade = Math.min(FADE, out[0].length, cut.tail[0].length);
    out.forEach((samples, c) => {
      for (let i = 0; i < fade; i++) {
        const w = (i + 1) / (fade + 1);
        samples[i] = cut.tail[c][i] * (1 - w) + samples[i] * w;
      }
    });
    cut.drop = 0;
    cut.tail = null;
    return out;
  }

  const resampler = () => ({ at: 0, last: [0, 0] });

  // Linear interpolation whose read position carries across chunks, so a
  // changed speed leaves no seam. `ratio` is input frames per output frame.
  function resample(state, channels, ratio) {
    const length = channels[0].length;
    if (!length) return channels;
    const count = Math.max(0, Math.ceil((length - 1 - state.at) / ratio));
    const out = channels.map((samples, c) => {
      const result = new Float32Array(count);
      for (let n = 0; n < count; n++) {
        const at = state.at + n * ratio;
        const i = Math.floor(at);
        const a = i < 0 ? state.last[c] : samples[i];
        result[n] = a + (samples[i + 1] - a) * (at - i);
      }
      return result;
    });
    state.at += count * ratio - length;
    state.last = channels.map(c => c[length - 1]);
    return out;
  }

  return { LIMITS, FIXED, FADE, create, arrive, splicer, splice, resampler, resample };
})();
if (typeof module !== 'undefined') module.exports = SonoraBuffer;
