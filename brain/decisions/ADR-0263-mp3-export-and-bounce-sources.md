# ADR-0263 - MP3 export and the bounce source

- Status: Accepted (owner decision 2026-11-15, plan `ui.bounce_sources_mp3`)
- Date: 2026-11-15
- Item: `ui.bounce_sources_mp3`
- Supersedes: ADR-0182 §2 for MP3 only (AAC stays rejected)
- Amends: ADR-0054 §5 (the bounce wire), ADR-0182 §4 (wire words)
- Relates to: ADR-0085 (stems), ADR-0182 §1 and §3 (the seam, refusal never
  fallback), ADR-0007 §6 (contract change rules)

## Summary

*Navigation only; the sections below are the decision.*

- §1: MP3 is accepted: `lossy_codec_info(Mp3)` says accepted, and
  `LossyRegistry::add` takes an Mp3 factory. AAC stays rejected.
- §2: LAME (libmp3lame, LGPL-2.0-or-later) is linked dynamically only.
- §3: `SONORA_MP3=AUTO|ON|OFF`; static and MSVC builds default to OFF and
  refuse `file=mp3` by name.
- §4: protocol 94: `file=mp3`, `bitrate=` 320/256/192 for MP3, `vbr=0|2`,
  `source=main|output:<ids>|tracks:<ids>`, `each=1`, capability
  `mix.bounce.source`.
- §5: the interface gates on the capability, never on the version number.

## Context

The owner, using the app on 2026-11-15: "Bounce doesn't make MP3, and I
don't understand how to bounce one track only, or all of them." ADR-0182 §2
rejected MP3 because LAME's LGPL brings relink and source-offer obligations
to static and MSVC builds. The owner accepts those obligations for the
dynamic Linux build, where Debian already meets them. Bouncing a bus or a
few tracks needed mix.stems plus a hand solo; Pro Tools users expect a
Bounce Source chooser in the Bounce dialog itself.

## §1 MP3 accepted, AAC still rejected

`common/audiofile`'s codec table records MP3 as accepted (library LAME,
licence LGPL-2.0-or-later). The registry then takes an Mp3 factory like
Opus's. A build that registers none still refuses `start(Mp3)` by name,
"MP3 export is not available in this build (LAME not installed)" (ADR-0182
§3); the bounce never writes another format in its place. AAC's reasons in
ADR-0182 §2 are unchanged: FDK's licence and the patent pool.

## §2 LAME linked shared, never static

The Debian runtime package `libmp3lame0` goes in the image's package list
and `libmp3lame-dev` in the build image. Linking the shared object meets the
LGPL's relink right; Debian ships the copyright under
`/usr/share/doc/libmp3lame0/`, and the About text names LAME and its
licence. No static archive of LAME is ever linked: the licence audit runs
`ldd` on the engine in the image and expects `libmp3lame.so.0`.

## §3 Builds without LAME

CMake option `SONORA_MP3=AUTO|ON|OFF`, AUTO by default: on only when a shared
libmp3lame is found. Static-link configurations and the MSVC job default to
OFF: no factory is registered and `file=mp3` is refused by name, nothing
written. ON on MSVC requires a dynamic LAME DLL shipped beside the executable
with its LGPL notice. Windows releases exclude MP3 until the owner picks a
DLL package.

## §4 Wire (protocol 94)

Additive words on `mix.bounce` (`contracts/api/include/sonora/api/bounce.h`,
`bounce_source.h`):

- `file=mp3`. `bitrate=` is CBR for MP3 and only 320, 256 or 192 kb/s;
  absent, 320. `vbr=0|2` is LAME's V0/V2 and excludes `bitrate=`. `vbr=` is
  refused with any file but MP3, `bitrate=` with a lossless file. MP3 keeps
  the session's rate, so `rate=` is refused; the engine refuses a session
  rate MP3 cannot hold (above 48 kHz) by name, never resampling silently.
- `source=main|output:<id>[,<id>...]|tracks:<id>[,<id>...]`, absent = main.
  An output id is a bus id or 0 for the master; a track id is never 0. An
  empty list, a repeat or a non-number is refused.
- `each=1`: one file per output or per track, in a stems folder, by the
  mix.stems plan (ADR-0085). Refused with `source=main`. Without it, one
  output or a list of tracks gives ONE file (the tracks summed); a list of
  outputs without `each=1` is refused. With `each=1` the stems rules hold:
  offline only, no normalise. A single-file source follows mix.bounce's
  rules (real time, normalise allowed).
- mix.stems is unchanged and refuses `source=` and `each=` inside its
  bounce argument: its own words are `by=` and `tracks=`.
- Capability `mix.bounce.source` (`kCapabilityBounceSource`) in
  Hello::capabilities: announced only by an engine that renders a source.
  Until the engine side lands, the engine refuses `source=` other than main
  and `each=` by name rather than bouncing the main mix in their place.

The bump is a version (94; first reserved as 90, renumbered at the merge
with main at 92, 93 being another PR's) because `BounceFile` gains a value an older peer cannot name and the
source words change what a file holds: a peer of 93 or lower is refused at
Hello, as every protocol bump does.

## §5 The interface

The UI sends `source=` and `each=` only when Hello carries
`mix.bounce.source`; without it, it shows Main and the old stems block with
a one-line reason. MP3 is always offered; a build without LAME answers with
the held refusal of §3. The fake engine in `contracts/api/testing` refuses
the source words unless its Config lists the capability, so the interface's
tests exercise both engines.

## Consequences

- An MP3 factory (slice S3) and the source mapping in `engine/control`
  (slice S2) build on this contract without changing it.
- The image grows by `libmp3lame0` (about 400 KB).
- Offline bounces still do not run plug-in inserts; the dialog explains
  this and offers real time (plan §1). Offline inserts are a later item.
