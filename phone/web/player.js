// SPDX-License-Identifier: GPL-3.0-or-later
//
// The stream and the sound: reads /pcm into buffer.js's ring, reconnects by
// itself, and plays through one ScriptProcessorNode that pulls from the ring
// (ADR-0361 section 9). Deprecated, but it is the one continuous output an
// iPhone gives a plain-HTTP page: AudioWorklet needs a secure context. The
// page injects where to read from and who listens.
const SonoraPlayer = (Ring => {
  const BLOCK = 1024;        // bytes: the helper's 256 stereo s16 frames
  const STALL_MS = 4000;     // a stream this silent is dead, whatever TCP thinks
  const PULL = 4096;         // frames per callback: large, so a busy page is not a gap
  const REPORT_MS = 5000;

  // deps: base, mode(), onAudio(channels, rate), onBreak(), onChange()
  return function player(deps) {
    let context = null, gain = null, node = null, controller = null, ring = null;
    let volume = 1, muted = false, phase = 'idle', receivedAt = 0, streamRate = 0;
    let readGap = 0, callbackGap = 0, calledAt = 0;

    const set = value => {
      if (phase !== value) { phase = value; deps.onChange(); }
    };
    const applyGain = () => { if (gain) gain.gain.value = muted ? 0 : volume; };
    const resume = () => {
      const resumed = context.resume();
      if (resumed) resumed.catch(() => {});   // the button then asks for a tap
    };

    // The audio callback: only the ring is touched here, nothing that can wait.
    function pull(event) {
      const now = performance.now();
      if (calledAt) callbackGap = Math.max(callbackGap, now - calledAt);
      calledAt = now;
      const left = event.outputBuffer.getChannelData(0), right = event.outputBuffer.getChannelData(1);
      if (ring) Ring.pull(ring, left, right);
      else { left.fill(0); right.fill(0); }
    }

    function processor() {
      const make = (context.createScriptProcessor || context.createJavaScriptNode).bind(context);
      try { return make(PULL, 0, 2); } catch (error) { return make(PULL, 1, 2); }
    }

    function open() {
      // iOS: without this, Web Audio obeys the silent switch and the speaker
      // stays mute while headphones play.
      try { if (navigator.audioSession) navigator.audioSession.type = 'playback'; } catch (error) { /* older iOS */ }
      const Context = window.AudioContext || window.webkitAudioContext;
      // The phone's own rate, whatever the stream's: forcing one is a known
      // way to get a silent speaker. 'playback' asks for roomy device buffers.
      try { context = new Context({ latencyHint: 'playback' }); } catch (error) { context = new Context(); }
      context.onstatechange = deps.onChange;
      gain = context.createGain();
      gain.connect(context.destination);
      node = processor();   // held here: a collected node stops calling
      node.onaudioprocess = pull;
      node.connect(gain);
      applyGain();
    }

    // Inside the tap: resume, and one silent sample for the browsers that
    // count only a started source as permission.
    function unlock() {
      const silence = context.createBufferSource();
      silence.buffer = context.createBuffer(1, 1, context.sampleRate);
      silence.connect(context.destination);
      silence.start(0);
      resume();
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

    function connected(rate) {
      streamRate = rate;
      ring = ring ? Ring.restart(ring, rate) : Ring.create(deps.mode(), rate, context.sampleRate);
      deps.onBreak();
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
        connected(Number(response.headers.get('X-Sample-Rate')) || 48000);
        const reader = response.body.getReader();
        let rest = new Uint8Array(0), readAt = 0;
        for (;;) {
          const { value, done } = await reader.read();
          if (done) return 'retry';
          pet();
          const now = performance.now();
          if (readAt && !document.hidden) readGap = Math.max(readGap, now - readAt);
          readAt = now;
          const joined = new Uint8Array(rest.length + value.length);
          joined.set(rest);
          joined.set(value, rest.length);
          const whole = joined.length - joined.length % BLOCK;
          rest = joined.slice(whole);
          if (!whole) continue;
          live();
          set('live');
          receivedAt = now;
          const channels = decode(joined.subarray(0, whole));
          Ring.write(ring, channels);
          deps.onAudio(channels, streamRate);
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

    const ms = seconds => (seconds === null ? '-' : Math.round(seconds * 1000));

    // One short line for the helper's log (ADR-0361 section 9): what the
    // owner's phone did, without anyone holding a debugger to it.
    function statsLine() {
      const r = ring ? Ring.report(ring) : null;
      const line = [
        'phase=' + phase, 'state=' + context.state, 'hidden=' + (document.hidden ? 1 : 0),
        'ctx=' + context.sampleRate, 'stream=' + streamRate, 'base=' + ms(context.baseLatency || 0),
        'underruns=' + (r ? r.underruns : 0), 'silent_ms=' + (r ? r.silentMs : 0), 'trims=' + (r ? r.trims : 0),
        'target_ms=' + (r ? ms(r.target) : '-'), 'min_ms=' + (r ? ms(r.low) : '-'), 'max_ms=' + (r ? ms(r.high) : '-'),
        'corr_ppm=' + (r ? Math.round(r.corr * 1e6) : 0), 'read_gap_ms=' + Math.round(readGap),
        'cb_gap_ms=' + Math.round(callbackGap), 'ua=' + navigator.userAgent.replace(/[^\x20-\x7e]/g, '?'),
      ].join(' ');
      readGap = 0;
      callbackGap = 0;
      return line.slice(0, 480);
    }

    function report() {
      if (!context || phase === 'expired') return;
      fetch(deps.base + '/stats', { method: 'POST', headers: { 'X-Sonora': '1' }, body: statsLine(), cache: 'no-store' })
        .catch(() => {});   // the log is a help, never a reason to stop
    }

    return {
      // Only ever from a tap: browsers let no page start sound by itself.
      start() {
        if (!context) {
          open();
          set('retry');
          run();
          setInterval(report, REPORT_MS);
        }
        if (context.state !== 'running') unlock();
      },
      wake() { if (context && context.state !== 'running') resume(); },
      setVolume(value) { volume = value; applyGain(); },
      setMuted(value) { muted = value; applyGain(); deps.onChange(); },
      setMode() { if (ring) Ring.setMode(ring, deps.mode()); deps.onChange(); },
      started: () => context !== null,
      audible: () => context !== null && context.state === 'running',
      muted: () => muted,
      phase: () => phase,
      flowing: () => phase === 'live' && performance.now() - receivedAt < 1000,
      // The audio being held, in ms; null while there is none playing.
      delay: () => (phase === 'live' && ring && ring.playing ? Math.round(ring.level * 100) * 10 : null),
      // What the phone adds after the reserve: the callback's block and the
      // device (a Bluetooth headset can be large). It cannot cause an underrun.
      outputDelay: () => (context ? Math.round((PULL / context.sampleRate + (context.outputLatency || context.baseLatency || 0)) * 1000) : 0),
    };
  };
})(SonoraBuffer);
