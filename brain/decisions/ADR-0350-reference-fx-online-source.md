# ADR-0350: Reference FX online source - opt-in, external downloader, lossy-aware grades

> Amended by ADR-0362 (2026-12-09): the download, the downloader and its packaging were removed; only the lossy grade policy (section 5) stands.

- Status: Accepted (contract, PR-A of `planning/plans/ai.reference_fx_youtube.md`;
  the downloader process, the lossy_v1 grades and the UI land with PR-B)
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
3. Owner decision 2026-11-22 (replaces "not shipped"): `yt-dlp` and `ffmpeg` are
   installed as distribution package dependencies (`.deb` Recommends, ISO package
   list, install.sh offer), never vendored or embedded in the repository; the
   feature stays off by default in Preferences. Windows: follow-up. Sonora does
   not update the tool; the panel's notice says how (`sudo apt install
   --only-upgrade yt-dlp`, or `yt-dlp -U` for a user copy). Resolution: (`SONORA_YTDLP`, then pref, then `yt-dlp` on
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

## Contract as landed (PR-A)

No protocol version, no session format change, no new module: the seam is
neutral and header-only in `plugins/analyze` (no platform header, no network,
no process). The process edge (`ui/refx_online`, PR-B) implements it.

- `sonora/analyze/refx_online.h`
  - UrlPolicy: `normalize_online_url(text, NormalizedUrl&) -> UrlRefusal`.
    Accepts only `https://` on `youtube.com`, `www.youtube.com`,
    `m.youtube.com`, `music.youtube.com` (path `/watch`, exactly one `v=`) and
    `youtu.be/<id>`; the id is 11 of `[A-Za-z0-9_-]`. Output is always
    `https://www.youtube.com/watch?v=<id>` plus the id (the only part a log
    may show); `t`, `si`, `pp`, tracking and the fragment are dropped.
    Refusals: Empty, TooLong (> 2048 bytes), ControlCharacter (any byte
    <= 0x20 or 0x7f inside), Option (leading `-`), InsecureScheme (http),
    BadScheme, BadHost (userinfo, port, look-alike or other host), Playlist
    (`/playlist` or any `list=`), Channel (`/channel/`, `/c/`, `/user/`,
    `/@`), Search (`/results`), BadPath, BadVideoId.
  - OnlinePolicy: `OnlinePrefs{enabled=false, ack_version=0,
    keep_audio=false, ytdlp_path}` and `online_allowed(prefs, current_ack)`:
    off -> Disabled, `ack_version < kOnlineAckVersion` (1) -> NotAcknowledged.
    Bumping `kOnlineAckVersion` with the dialogue text asks again.
  - `open_online_fetch(prefs, link, out_dir, factory, out)`: policy, then
    the link, then `OnlineFetcherFactory::create()`; a refusal at any step
    creates nothing (the tests count creations).
  - `online_fetch_argv(exe, out_dir, url)`: the fixed vector
    `--no-playlist -f bestaudio -x --audio-format wav --ignore-config
    --no-write-thumbnail --no-write-subs -o <dir>/ref.%(ext)s --progress
    --newline -- <url>`; never cookies, user agent, referer, headers, proxy,
    credentials or `--exec`.
  - `OnlineFetcher { start(url, out_dir); poll() -> OnlineStatus{stage,
    percent, error, exit_code, stderr_tail (<= 200 bytes, no URL),
    output_file}; cancel(); }`; stages Idle, Downloading, Converting, Done,
    Failed; errors Disabled, NotAcknowledged, ToolMissing, ToolTooOld,
    InvalidUrl, Unavailable, Cancelled, ToolFailed.
- `sonora/analyze/refx_online_fakes.h`: `FakeOnlineFetcher` (Ok, Fail,
  Private, Hang; one step per poll, no clock) and `FakeOnlineFetcherFactory`
  (counts creations, can simulate a missing tool).
- `plugins/analyze/tests/data/fake-ytdlp.sh` (FakeYtdlp, for the edge's
  tests via `SONORA_YTDLP`): `FAKE_YTDLP_MODE` = ok, fail, private, hang
  (ignores SIGTERM, keeps a child), spam, argv-echo (`FAKE_YTDLP_ARGV_FILE`).
- `sonora.refx/1` amendment (additive, ADR-0339): optional root object
  `source: {kind: local|online_lossy, codec_class: lossless|lossy|unknown,
  grade_policy: none|lossy_v1}`, exactly those three keys
  (`sonora/analyze/refx_source.h`; `RefxReport::source` is a
  `std::optional`). Absent = local; the writer then omits it, so existing
  reports and readers are unchanged. An online source or a lossy/unknown
  codec requires `lossy_v1` (parser, writer and schema `if/then`). No `url`
  or path: the parser refuses unknown keys, the schema has
  `additionalProperties: false`, and the privacy gate still refuses `url` at
  any depth.
- Test: `analyze_refx_online_contract` (label `analyze`).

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
- Open: licences (yt-dlp Unlicense; ffmpeg LGPL/GPL per the Debian build), stale
  repository versions, ISO size, Windows packaging.
- Unverified (researcher): yt-dlp flags and output by version, its licence,
  real codec and band cut-off, whether the image pulls the tool in, service
  behaviour under captcha/blocks.

## Alternatives rejected

- Vendoring or embedding the downloader binary/code: Sonora would distribute it and
  own its updates and legal exposure. (Installing it as a distro package is the
  decision above.)
- A built-in HTTP client or library call in the engine: network inside the
  real-time product, against the "audio never leaves the machine" promise.
- On by default or no acknowledgement: the risk must be a conscious choice.
- Playlists, other sites, cookies: widens the harm and the attack surface.
- Keeping the audio and the URL in the report: breaks the privacy gate and
  the redistribution rule.
- Not downgrading grades: would present measurements on lossy audio as reliable.
