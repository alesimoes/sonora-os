// SPDX-License-Identifier: GPL-3.0-or-later
//
// The stream and the sound: reads /pcm, reconnects by itself, and schedules
// what buffer.js says. The page injects where to read from and who listens.
const SonoraPlayer = (({ create: newBuffer, arrive, splicer, splice, resampler, resample }) => {
  const BLOCK = 1024;        // bytes: the helper's 256 stereo s16 frames
  const STALL_MS = 4000;     // a stream this silent is dead, whatever TCP thinks

  // deps: base, mode(), rate(), onAudio(channels, rate), onBreak(), onChange()
  return function player(deps) {
    let context = null, gain = null, controller = null;
    let buffer = null, cut = splicer(), shape = resampler(), next = 0;
    let volume = 1, muted = false, phase = 'idle', receivedAt = 0;

    const set = value => {
      if (phase !== value) { phase = value; deps.onChange(); }
    };
    const applyGain = () => { if (gain) gain.gain.value = muted ? 0 : volume; };

    function open() {
      const Context = window.AudioContext || window.webkitAudioContext;
      const options = { latencyHint: 'interactive' };
      // The stream's own rate spares a conversion where the phone takes it.
      if (deps.rate() === 44100 || deps.rate() === 48000) options.sampleRate = deps.rate();
      try { context = new Context(options); } catch (error) { context = new Context({ latencyHint: 'interactive' }); }
      context.onstatechange = deps.onChange;
      gain = context.createGain();
      gain.connect(context.destination);
      applyGain();
    }

    function decode(bytes) {
      const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
      const channels = [new Float32Array(bytes.byteLength / 4), new Float32Array(bytes.byteLength / 4)];
      for (let i = 0; i < channels[0].length; i++) {
        // The helper's full scale is 32767: that is 0 dBFS.
        channels[0][i] = view.getInt16(i * 4, true) / 32767;
        channels[1][i] = view.getInt16(i * 4 + 2, true) / 32767;
      }
      return channels;
    }

    function schedule(channels, streamRate) {
      if (context.state !== 'running') return;
      const now = context.currentTime, rate = context.sampleRate;
      const act = arrive(buffer, {
        now: performance.now() / 1000, duration: channels[0].length / streamRate,
        queued: next - now, pending: cut.drop / streamRate, hidden: document.hidden,
      });
      if (act.restart) {
        next = Math.max(next, Math.ceil((now + buffer.target) * rate) / rate);
        cut = splicer();
        shape = resampler();
        deps.onChange();
      }
      next += Math.round(act.pad * rate) / rate;
      cut.drop += Math.round(act.skip * streamRate);
      const out = resample(shape, splice(cut, channels), streamRate / rate * act.speed);
      if (!out[0].length) return;
      const block = context.createBuffer(2, out[0].length, rate);
      block.getChannelData(0).set(out[0]);
      block.getChannelData(1).set(out[1]);
      const source = context.createBufferSource();
      source.buffer = block;
      source.connect(gain);
      source.start(next);
      next += block.duration;
    }

    // One connection, to its end. Returns the phase to show while waiting.
    async function connection(abort, live) {
      let watchdog = 0;
      const pet = () => {
        clearTimeout(watchdog);
        watchdog = setTimeout(() => abort.abort(), STALL_MS);
      };
      try {
        pet();
        const response = await fetch(deps.base + '/pcm', { signal: abort.signal, cache: 'no-store' });
        if (response.status === 404) return 'expired';
        if (response.status === 503) return 'noaudio';
        if (!response.ok) return 'retry';
        const streamRate = Number(response.headers.get('X-Sample-Rate')) || 48000;
        const reader = response.body.getReader();
        buffer = newBuffer(deps.mode());   // every connection measures again
        deps.onBreak();
        let rest = new Uint8Array(0);
        for (;;) {
          const { value, done } = await reader.read();
          if (done) return 'retry';
          pet();
          const joined = new Uint8Array(rest.length + value.length);
          joined.set(rest);
          joined.set(value, rest.length);
          const whole = joined.length - joined.length % BLOCK;
          rest = joined.slice(whole);
          if (!whole) continue;
          live();
          set('live');
          receivedAt = performance.now();
          const channels = decode(joined.subarray(0, whole));
          deps.onAudio(channels, streamRate);
          schedule(channels, streamRate);
        }
      } catch (error) {
        return 'retry';
      } finally {
        clearTimeout(watchdog);
        abort.abort();
      }
    }

    async function run() {
      let wait = 500, failures = 0;
      for (;;) {
        controller = new AbortController();
        const end = await connection(controller, () => { wait = 500; failures = 0; });
        if (end === 'expired') { set('expired'); return; }
        failures++;
        set(end === 'noaudio' ? 'noaudio' : failures > 3 ? 'lost' : 'retry');
        await new Promise(resolve => setTimeout(resolve, wait));
        wait = Math.min(8000, wait * 2);
      }
    }

    return {
      // Only ever from a tap: browsers let no page start sound by itself.
      start() {
        if (!context) {
          open();
          set('retry');
          run();
        }
        if (context.state !== 'running') context.resume();
      },
      wake() { if (context && context.state !== 'running') context.resume(); },
      setVolume(value) { volume = value; applyGain(); },
      setMuted(value) { muted = value; applyGain(); deps.onChange(); },
      setMode() { if (buffer) buffer = newBuffer(deps.mode()); deps.onChange(); },
      started: () => context !== null,
      audible: () => context !== null && context.state === 'running',
      muted: () => muted,
      phase: () => phase,
      flowing: () => phase === 'live' && performance.now() - receivedAt < 1000,
      // The delay being held, in ms; null while there is none to claim.
      delay: () => (phase === 'live' && buffer && buffer.settled ? Math.round(buffer.target * 1000) : null),
    };
  };
})(SonoraBuffer);
