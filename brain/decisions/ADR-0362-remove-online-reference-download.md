# ADR-0362: Remove the online reference download (yt-dlp)

- Status: Accepted. Amends ADR-0350 (the download half is withdrawn).
- Date: 2026-12-09

## Context

ADR-0350 let the Reference FX panel take a video link, run the user's `yt-dlp`
and `ffmpeg`, and analyse the downloaded audio. The owner decided on 2026-12-09
to remove it entirely: downloading copyrighted audio is a copyright risk the
project does not want to carry, even behind an opt-in and a notice.

## Decision

1. Everything that downloads audio is gone: the link line and the first-use
   notice, the Preferences page for online references, the downloader process
   edge (`ui/refx_online`), the fetcher/URL/consent seam (`refx_online.h`), the
   library of origin notes, the `yt-dlp` and `ffmpeg` entries in the `.deb`
   Recommends, the ISO package list and `install.sh` (including its
   `--with-deps` option), and their tests and the fake downloader.
2. The reference by local file stays: "From reference..." analyses a WAV/BWF
   chosen on disk, unchanged.
3. No socket command, wire message or protocol version changes: the feature
   lived entirely in the UI and the analyzer's command line.
4. Kept on purpose: the `lossy_v1` grade policy, the optional `source` field of
   `sonora.refx/1` and `reference-fx --source-kind/--codec-class`. They describe
   a lossy source in general, a report already written may carry them, and
   removing them would be a schema change for no gain. The panel still shows the
   lossy badge for such a report.
5. A saved preference (`online_references/*`) is simply no longer read.

## Consequences

ADR-0350 sections 1-4 and the plan `ai.reference_fx_youtube` are superseded;
section 5 (lossy grades) stands. `ui_refx_online_fetcher`, red in the nightly,
existed only for this feature and is removed with it.
