// SPDX-License-Identifier: GPL-3.0-or-later
//
// The phone page's jitter buffer (ADR-0361 section 9). No DOM and no Web
// Audio: the network writes stereo float blocks in, the audio callback pulls
// fixed-size output blocks out. Compiled into the page; test_buffer.js runs it
// under node.
//
// One continuous output, pulled: a ring of the stream's samples and a read
// position that moves at stream rate / context rate, so the rate conversion
// has no seams and no block boundaries to schedule. Stability before delay:
// nothing plays until the reserve is full, an underrun plays silence until it
// is full again (never a drip of fragments), and on Automatic every underrun
// makes the reserve larger. Clock drift is taken up by a rate change too small
// to hear; a large backlog is cut once, with a crossfade.
const SonoraBuffer = (() => {
  const LIMITS = {
    ring: 10,            // seconds the ring holds; a backlog past it is cut
    grow: 0.5,           // Automatic: seconds added at each underrun
    max: 3,              // the largest reserve Automatic grows to
    fade: 256,           // output frames faded in or out at an underrun's edges
    smooth: 4,           // seconds: the time constant of the measured reserve
    gain: 0.02,          // rate correction per unit of relative reserve error
    correction: 0.002,   // the largest rate correction: 0.2 %, about 3.5 cents
    excess: 0.5,         // seconds over the reserve that are cut at once
  };
  // Seconds of reserve. Only Automatic grows; a fixed choice is the operator's.
  const MODES = { auto: 1, low: 0.5, medium: 1, high: 2 };

  function create(mode, streamRate, contextRate) {
    const frames = Math.ceil(LIMITS.ring * streamRate);
    return {
      mode: MODES[mode] ? mode : 'auto', target: MODES[mode] || MODES.auto,
      streamRate, ratio: streamRate / contextRate, contextRate,
      left: new Float32Array(frames), right: new Float32Array(frames), frames,
      written: 0, pos: 0,              // absolute stream frames
      playing: false, started: false, fadeIn: 0,
      level: 0, corr: 0,               // smoothed reserve, rate correction
      from: 0, crossfade: 0, retarget: false,
      underruns: 0, silent: 0, trims: 0, low: Infinity, high: 0,
    };
  }

  // Seconds of audio waiting to be played.
  const reserve = r => (r.written - r.pos) / r.streamRate;

  function write(r, channels) {
    const n = channels[0].length;
    for (let i = 0; i < n; i++) {
      const at = (r.written + i) % r.frames;
      r.left[at] = channels[0][i];
      r.right[at] = channels[1][i];
    }
    r.written += n;
    // Past the ring the oldest samples are gone: jump to the reserve.
    if (r.written - r.pos > r.frames - r.streamRate) {
      r.pos = r.written - r.target * r.streamRate;
      r.crossfade = 0;
      r.trims++;
    }
  }

  // A new choice takes effect at once, downwards too.
  function setMode(r, mode) {
    r.mode = MODES[mode] ? mode : 'auto';
    r.target = MODES[r.mode];
    r.retarget = true;
  }

  // A new connection: the stream starts again, the reserve learnt stays.
  function restart(r, streamRate) {
    if (streamRate !== r.streamRate) return create(r.mode, streamRate, r.contextRate);
    r.pos = r.written;
    r.playing = false;
    r.crossfade = 0;
    return r;
  }

  function sample(r, channel, at) {
    const i = Math.floor(at);
    const a = channel[i % r.frames];
    return a + (channel[(i + 1) % r.frames] - a) * (at - i);
  }

  // Cuts a backlog down to the reserve, fading from what would have played.
  function trim(r) {
    const over = reserve(r) - r.target;
    const due = r.retarget ? over > 0.05 : r.level - r.target > LIMITS.excess && over > LIMITS.excess;
    r.retarget = false;
    if (!due) return;
    r.from = r.pos;
    r.pos += Math.floor(over * r.streamRate);
    r.crossfade = LIMITS.fade;
    r.level = r.target;
    r.trims++;
  }

  function begin(r) {
    r.playing = true;
    r.started = true;
    r.fadeIn = LIMITS.fade;
    r.level = reserve(r);
    // What arrived during a long silence is old: play from the reserve.
    if (reserve(r) > r.target + LIMITS.excess) r.pos = r.written - r.target * r.streamRate;
  }

  function underrun(r, outL, outR, made) {
    const fade = Math.min(LIMITS.fade, made);
    for (let k = 0; k < fade; k++) {
      const w = (fade - k) / (fade + 1);
      outL[made - fade + k] *= w;
      outR[made - fade + k] *= w;
    }
    r.underruns++;
    r.playing = false;
    if (r.mode === 'auto') r.target = Math.min(LIMITS.max, r.target + LIMITS.grow);
  }

  function steer(r, n, held) {
    const alpha = Math.min(1, n / (r.contextRate * LIMITS.smooth));
    r.level += (held - r.level) * alpha;
    const error = (r.level - r.target) / r.target;
    r.corr = Math.max(-LIMITS.correction, Math.min(LIMITS.correction, error * LIMITS.gain));
    r.low = Math.min(r.low, held);
    r.high = Math.max(r.high, held);
  }

  // Fills outL and outR (the same length) with the next output frames.
  function pull(r, outL, outR) {
    const n = outL.length;
    if (!r.playing && reserve(r) >= r.target) begin(r);
    if (!r.playing) {
      outL.fill(0);
      outR.fill(0);
      if (r.started) r.silent += n;
      return;
    }
    trim(r);
    // Measured before this block is taken: what the callback finds waiting.
    const held = reserve(r);
    const step = r.ratio * (1 + r.corr);
    const last = r.written - 1;
    const can = last >= r.pos ? Math.floor((last - r.pos) / step) + 1 : 0;
    const made = Math.min(n, can);
    for (let k = 0; k < made; k++) {
      const at = r.pos + k * step;
      let l = sample(r, r.left, at), rr = sample(r, r.right, at);
      if (r.crossfade > 0) {
        const w = 1 - r.crossfade / (LIMITS.fade + 1), old = r.from + k * step;
        l = sample(r, r.left, old) * (1 - w) + l * w;
        rr = sample(r, r.right, old) * (1 - w) + rr * w;
        r.crossfade--;
      }
      if (r.fadeIn > 0) {
        const w = 1 - r.fadeIn / (LIMITS.fade + 1);
        l *= w;
        rr *= w;
        r.fadeIn--;
      }
      outL[k] = l;
      outR[k] = rr;
    }
    r.from += made * step;
    r.pos += made * step;
    if (made < n) {
      outL.fill(0, made);
      outR.fill(0, made);
      r.silent += n - made;
      underrun(r, outL, outR, made);
      return;
    }
    steer(r, n, held);
  }

  // The counters since the last call, in a form for the stats line.
  function report(r) {
    const out = {
      underruns: r.underruns, silentMs: Math.round(r.silent / r.contextRate * 1000), trims: r.trims,
      target: r.target, low: r.low === Infinity ? null : r.low, high: r.high, corr: r.corr,
    };
    r.low = Infinity;
    r.high = 0;
    return out;
  }

  return { LIMITS, MODES, create, write, pull, setMode, restart, reserve, report };
})();
if (typeof module !== 'undefined') module.exports = SonoraBuffer;
