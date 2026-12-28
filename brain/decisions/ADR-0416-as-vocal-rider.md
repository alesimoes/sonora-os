# ADR-0416: AS Vocal Rider, an automatic fader

Status: Accepted (built and measured 2026-12-28).

## Summary

A new native processor `vocal_rider` ("AS Vocal Rider", `org.sonora.vocal_rider`),
class A target, latency 0. It reads the voice's K-weighted level and moves one
gain for all channels toward a target, inside a range, and returns to unity
below an idle level. It is installed.
It does not write automation.

## 1. Parameters

`target` (-36..-6 dB), `range_min` (-12..0 dB), `range_max` (0..12 dB),
`attack` (slow, fast), `idle_level` (-70..-20 dB), `output` (-12..12 dB),
`bypass`. No side chain.

## 2. Law

`plugins/native/vocal_rider/src/rider_law.h`, per sample:

- power: mean over channels of the K-weighted squares (ITU-R BS.1770-5
  Annex 1, `dsp::k_weighting`). The mean, not the standard's sum: one voice on
  two channels must read as on one, or a target would depend on the track.
- voice or idle: a 10 ms one-pole on the power; voice at `idle_level`, idle
  3 dB under it.
- level: a one-pole on the power, updated only while the 10 ms reading is at or
  above `idle_level`. A breath or a pause must not lower the reading, or the
  next word jumps. It starts at the target, so the fader starts from unity.
- wanted gain: `clamp(target - level, range_min, range_max)` with voice, 0 dB
  idle. Unity rather than a hold: after a quiet phrase a held boost would raise
  exactly the breaths this control exists to leave alone.
- ride: one-pole in dB toward the wanted gain.

| | level | down | up |
|---|---|---|---|
| slow | 300 ms | 200 ms | 800 ms |
| fast | 100 ms | 30 ms | 150 ms |

These times are our choice; none is measured against or fitted to another
product (ADR-0004). The idea of the class is public (research note
`2026-12-27-reference-gear-per-plugin.md` section 8, second-hand).

## 3. What the editor shows

Meters `in`, `out`, `ride` (dB), `level` (dB), `active`. The faceplate
(`FaceRiderFader.qml`) draws a fader that stands where `ride` stands, with the
range marked. It is not draggable.

## 4. Writing the moves as automation: open

A plug-in's meter is telemetry for the editor. No contract turns it into track
automation: that needs an operation (or an offline render of the ride into a
volume lane) with its own undo and preview (ADR-0011 4.1). Contracts are not
changed here.

## 5. Also open

Measured 2026-12-28 (desktop i7-11800H, Release, 48 kHz, 128 frames, 20 s): p99.9 6.4 us, inside class A (20 us). Golden files are committed and the bundle is installed.

- A music side chain, so the target follows the mix (needs no contract; not asked).
- Look-ahead, so a sudden shout is caught at its start (would add latency).
- A listening pass on the four factory presets.

## 6. Tests

`dsp_vocal_rider` (target, range, idle, breaths, slow and fast, channel link,
block size) and `native_vocal_rider` (common harness).
