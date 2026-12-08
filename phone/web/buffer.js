// SPDX-License-Identifier: GPL-3.0-or-later
//
// The phone page's jitter buffer (ADR-0361 section 8). No DOM and no Web
// Audio: arrivals go in, what to do with the schedule comes out. Times are in
// seconds. Compiled into the page; test_buffer.js runs it under node.
//
// Stability before delay. The reserve is calculated, then held: it starts at a
// safe floor, the first seconds can only raise it, and every underrun raises
// it again. The stream is never played faster or slower, and audio is cut
// only when the page is far behind.
const SonoraBuffer = (() => {
  const LIMITS = {
    floor: 0.2,         // Automatic's least, and what it holds while measuring
    max: 1,
    margin: 0.06,
    step: 0.1,          // added at each underrun
    measure: 3,         // seconds of arrivals
    samples: 30,
    interruption: 2,    // a silence this long is not jitter
    periods: 4,         // the reserve covers this many of the phone's buffers
    window: 5,          // "far behind" must last this long
    excess: 0.3,        // far behind: even the latest arrival had this to spare
    runaway: 1,         // this much over is cut at once
    block: 0.04,        // the least audio in one scheduled source
  };
  const FIXED = { low: 0.12, medium: 0.25, high: 0.5 };

  const percentile = (values, p) => {
    const sorted = values.slice().sort((a, b) => a - b);
    return sorted[Math.min(sorted.length - 1, Math.floor(p * sorted.length))];
  };

  // `device` is the audio context's baseLatency: the phone takes audio in
  // lumps of about that, so a reserve of a few lumps is the least that works.
  function create(mode, device = 0) {
    const floor = Math.min(LIMITS.max, Math.max(FIXED[mode] || LIMITS.floor, LIMITS.periods * (device || 0)));
    return { target: floor, settled: Boolean(FIXED[mode]), lastAt: null, since: 0, media: 0,
             offsets: [], durations: [], low: Infinity, lowSince: 0 };
  }

  function computed(state) {
    const earliest = Math.min.apply(null, state.offsets);
    const late = percentile(state.offsets.map(o => o - earliest), 0.99);
    return Math.min(LIMITS.max, late + percentile(state.durations, 0.95) + LIMITS.margin);
  }

  function watch(state, now) {
    state.low = Infinity;
    state.lowSince = now;
  }

  function restartMeasure(state, now) {
    state.since = now;
    state.media = 0;
    state.offsets = [];
    state.durations = [];
  }

  // The measurement is over. It only ever raises the reserve: lowering it
  // would mean cutting audio to buy a risk.
  function settle(state, queued, act) {
    const value = Math.max(state.target, computed(state));
    if (!act.restart) act.pad = Math.max(0, value - Math.max(queued, state.target));
    state.target = value;
    state.settled = true;
  }

  // Cuts back only a backlog that is large and stays: what a long stall left
  // behind, or a computer clock that runs well ahead of the phone's.
  function hold(state, now, queued, act) {
    state.low = Math.min(state.low, queued);
    if (queued - state.target > LIMITS.runaway) {
      act.skip = queued - state.target;
    } else if (now - state.lowSince < LIMITS.window) {
      return;
    } else if (state.low - state.target > LIMITS.excess) {
      act.skip = state.low - state.target;
    }
    watch(state, now);
  }

  // One block off the network. `queued` is the audio still scheduled before
  // it, `pending` what an earlier skip has yet to remove, `hidden` a page in
  // the background (its timers are throttled, so its gaps say nothing).
  function arrive(state, { now, duration, queued, pending = 0, hidden = false }) {
    const act = { restart: false, pad: 0, skip: 0 };
    const fresh = state.lastAt === null;
    const interrupted = fresh || now - state.lastAt > LIMITS.interruption;
    state.lastAt = now;
    if (interrupted && !state.settled) restartMeasure(state, now);
    state.media += duration;
    if (!state.settled) {
      state.offsets.push(now - state.media);
      state.durations.push(duration);
    }
    if (interrupted || queued <= 0) {
      if (!interrupted && !hidden) state.target = Math.min(LIMITS.max, state.target + LIMITS.step);
      act.restart = true;
      watch(state, now);
      // A new choice of delay takes effect at once, downwards too.
      if (fresh && queued > state.target) act.skip = queued - state.target;
    }
    if (!state.settled) {
      if (now - state.since >= LIMITS.measure && state.offsets.length >= LIMITS.samples) settle(state, queued, act);
    } else if (!act.restart) {
      hold(state, now, queued - pending, act);
    }
    return act;
  }

  const batcher = () => ({ parts: [], frames: 0 });

  // Gathers small reads into one block of at least `minimum` frames; null
  // until there is one. Hundreds of tiny sources a second are hard work for a
  // phone and each seam is a chance to click.
  function batch(state, channels, minimum) {
    state.parts.push(channels);
    state.frames += channels[0].length;
    if (state.frames < minimum) return null;
    const out = channels.map((_, c) => {
      const joined = new Float32Array(state.frames);
      let at = 0;
      for (const part of state.parts) {
        joined.set(part[c], at);
        at += part[c].length;
      }
      return joined;
    });
    state.parts = [];
    state.frames = 0;
    return out;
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

  // Linear interpolation whose read position carries across chunks, so the
  // rate conversion leaves no seam. `ratio` is input frames per output frame.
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

  return { LIMITS, FIXED, FADE, create, arrive, batcher, batch, splicer, splice, resampler, resample };
})();
if (typeof module !== 'undefined') module.exports = SonoraBuffer;
