# ADR-0350: Reference FX online source - opt-in, external downloader, lossy-aware grades

- Status: Proposed (plan only; the code and contract land with PR-A in
  `planning/plans/ai.reference_fx_youtube.md`)
- Date: 2026-11-22
- Plan: `planning/plans/ai.reference_fx_youtube.md`
- Composes with: ADR-0339 (report, privacy gate), ADR-0324 (grade vocabulary),
  ADR-0346 (space style), the Tone Match runner pattern.

## Context

The owner asked (2026-11-22) to use a video link as the reference of
`reference_fx` and to download the audio for real. Known and accepted by the
owner: the service's terms may forbid downloading, the audio may be
copyrighted, the audio is lossy (AAC/Opus) which degrades reverb, dynamics and
saturation measurement, and until now `reference_fx` used no network ("audio
never leaves the machine"; #1183 removed network code from the assistant).

## Decision

1. Off by default (Preferences, "Allow online references"); a versioned
   first-use acknowledgement (terms, rights, lossy quality).
2. Only by explicit user action on one video link; never automatic, never a
   playlist, channel or search, never cookies or login. Four fixed hosts; the
   link is normalised to `watch?v=<id>`; options and `list=` are refused.
3. The downloader is NOT shipped, installed or updated by Sonora: an external
   executable the user installs (`SONORA_YTDLP`, then pref, then `yt-dlp` on
   PATH). Run from the UI process as an argument vector (never a shell), fixed
   flags, `--ignore-config`, `--` before the URL, process group, cancellation by
   poll count, no root. The engine and `sonora-analyze` stay without network.
4. Downloaded audio lives in a 0700 session cache directory and is deleted at
   the end (or kept only by explicit preference); never redistributed or sent.
5. `sonora.refx/1` gains an optional `source` object (additive amendment): the
   `lossy_v1` policy caps reverb/dynamics/delay at Approximate, makes saturation
   "Not reached" and excludes the codec cut-off band. The URL is not in the
   schema (the privacy gate refuses `url`); it is an origin note in the owner's
   library only.
6. Sonora sends nothing but what the user's own downloader sends for the link:
   no User-Agent, no telemetry, no update check.
7. Out: other sites, playlists, subtitles, cookies, video, agent-triggered
   downloads, shipping the tool, any upload.

## Rationale

The owner decided; the design minimises the harm surface: opt-in, one link at a
time, no bundled tool (Sonora does not distribute or link it), no residual
audio, honest grades. An external tool keeps legal and maintenance weight with
the user, and the network out of the engine.

## Consequences

- A new process-spawning edge module (`ui/refx_online`): injection and cleanup
  are the main review focus.
- The downloader breaks whenever the service changes; the app only reports it.
- Lossy sources produce lower grades by design.
- Unverified (researcher): yt-dlp flags and output by version, its licence,
  real codec and band cut-off, whether the image pulls the tool in, service
  behaviour under captcha/blocks.

## Alternatives rejected

- Bundling or auto-installing the downloader: Sonora would distribute it and own
  its updates and legal exposure.
- A built-in HTTP client or library call in the engine: network inside the
  real-time product, against the "audio never leaves the machine" promise.
- On by default or no acknowledgement: the risk must be a conscious choice.
- Playlists, other sites, cookies: widens the harm and the attack surface.
- Keeping the audio and the URL in the report: breaks the privacy gate and
  the redistribution rule.
- Not downgrading grades: would present measurements on lossy audio as reliable.
