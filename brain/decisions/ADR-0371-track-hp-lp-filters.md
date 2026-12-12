# ADR-0371: Built-in track high-pass and low-pass filters

Status: Accepted (rt-engineer, 2026-12-12; plan `planning/plans/track-hp-lp-filters.md`).

## Summary

Every audio track's strip has a high-pass (20 Hz to 2 kHz, default 80 Hz)
and a low-pass (1 to 20 kHz, default 12 kHz), each with an In switch and a
12 or 24 dB/oct slope; both start out. They are `TrackMix::filters`, a strip
setting carried in `SetMix` like the fader: saved in the session (format
35), not an undo step. The engine runs them on the audio thread right after
the track's source (input or playback, at the source's width) and before
its inserts and fader, as minimum-phase Butterworth sections
(`dsp::TrackFilterBank`, common/dsp) with no latency. Out is bit-exact; a
frequency move glides, a switch or slope change crossfades over 10 ms.
Live playback, render in place and the offline bounce all run the one
function, so they agree. Protocol 123 (the mix's new key), window format
28; the interface commands `track.hpf.toggle` and `track.lpf.toggle` have no
default key.

## Context

The owner asked for a low-pass and a high-pass on every track (2026-12-12).
Until now a cut needed an EQ plug-in in an insert slot; the mix assistant
inserts one for its low cut. Consoles and both reference DAWs put cleanup
filters on the channel itself, before dynamics.

## Decision

1. **Values.** `model::TrackFilters {hp, lp}` of `TrackFilter {enabled,
   freq_hz, slope_db}` (`common/model/include/sonora/model/track_filters.h`),
   in `TrackMix`. Ranges and defaults are constants there;
   `clamp_track_filters()` is what an interface applies after a drag, and
   `track_filters_problem()` what the model and the file refuse. The
   control API re-exports them in `contracts/api/.../track_filters.h` with
   the two helpers the interface uses (toggle, set clamped).
2. **Not undoable.** The plan asked for one undo step per gesture; ADR-0009
   §3 keeps every mix value (faders, pans, sends, Record Safe) out of edit
   undo, and a strip filter is a mix value. Following the plan would have
   made filters the only strip setting Undo reaches, through a new
   operation the variant list cannot afford (code-structure rule). The
   filters follow the fader: saved, not undone. Making strip settings
   undoable is a separate decision for all of them.
3. **Wire and file.** `SetMix`, `AddTrack` and the undo window carry
   `"filters"` only when not the default, so older bytes are unchanged; a
   peer of 122 or lower refuses the key, hence protocol 123 and window
   format 28. The session file writes it on an audio track only when not
   the default (format 35; 34 belongs to another open change, and a 34 file
   reads as a 33). A MIDI or instrument track with filters is refused: v1
   filters an audio track's source.
4. **Place in the chain.** After the input trim and polarity of the source
   path (the engine has neither yet; the hook is where they will sit),
   before the first insert, pre-fader: `Session::render_source()` filters
   what `render_source_raw()` produced (`engine/core/src/track_filter_hook.cpp`).
   A widened mono track (ADR-0367) is filtered while still mono, before the
   widening insert: one channel, cheaper, the same result.
5. **DSP.** RBJ/bilinear Butterworth: one section (Q 0.7071) for 12 dB/oct,
   two cascaded (Q 0.5412 and 1.3066) for 24, run as trapezoidal SVFs (safe
   under modulation). The frequency glides in the log domain (20 ms time
   constant) with coefficients recomputed on a 32-sample grid counted from
   the stage's engagement, so the output does not depend on the host's
   block size. A switch crossfades filtered and dry over 10 ms; a slope
   change fades to dry, switches with clear state, and fades back. Out and
   faded, the stage is skipped and the buffer untouched.
6. **Real time.** One bank per engine track, two channels, allocated and set
   to the rate when the session is built. The values reach the audio thread
   as one packed 64-bit atomic on `Track` (frequency to 0.01 Hz, switches),
   written by `PlaybackController::apply_mix()` as the fader is; no
   allocation, lock, log or throw. A row whose document track changed
   (a reorder, a load) snaps its bank to the new track's values with clear
   state.
7. **Render paths.** The offline bounce builds its own session and applies
   the document's mix through the same `apply_mix()`; render in place uses
   the live session (and so its banks). Tests: through Session::process the
   bank's output is what reaches the inserts (bit-exact) and block sizes 64,
   100 and 256 render the same bits; an offline pre-fader bounce of a mono
   track nulls to -120 dBFS against the bank run on its own dry render. A
   null of a live render against a bounce of the same document (and a
   stereo source) is a follow-up.
9. **Mix order and denormals (review of #1316).** The filter word rides
   `PlanTrackMix::filters` and is read through `mix_view()`, so while the
   atomics hold a row's previous track the plan's filters play
   (ADR-0023 §4). The audio thread sets no flush-to-zero, so the SVF state
   snaps to 0 below 1e-30 on the 32-sample grid: deterministic, block-size
   independent, and cheaper than a per-call FP-mode switch. A side that
   starts playing again (mono to stereo) starts from clear state.
8. **Interface.** An HPF/LPF row above the inserts on every Mix strip:
   knobs, values and slope toggles on a wide strip; two switches with their
   frequencies on a narrower one, a right-click opening the knobs in a
   popover. A tall Edit-window header shows the narrow form. The commands
   `track.hpf.toggle` and `track.lpf.toggle` (Interface domain) act on the
   target or the selected track; no shipped profile binds them.

## Consequences

- Instrument tracks, buses and the Master have no strip filters in v1; the
  mix assistant still inserts an EQ for its low cut. Both are follow-ups,
  as is automation of the filter frequency.
- A filter's settings ride the mix, so they are in every mix snapshot,
  template and import that carries a `TrackMix`.
- Any later source-stage processing (input trim, polarity) goes before the
  filters in `render_source()`.
