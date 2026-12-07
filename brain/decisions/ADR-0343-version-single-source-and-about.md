# ADR-0343: One source for the version, and about.get

- Status: Accepted
- Date: 2026-11-22
- Plan: `planning/plans/app.about_and_update_check.md` (PR 1, contract)
- Amends: none. Respects ADR-0007 (module DAG, contracts on `common/base`
  only), ADR-0008 (neutral modules), ADR-0012 (the image's build id keys the
  plugin cache)
- Protocol: 112 (command `about.get`, capability `about`)

## Summary

`cmake/SonoraVersion.cmake` is the one formula for Sonora's version, build
id and commit date; `tools/build-id.sh` is the same formula for shell
callers, and a test runs both on the same repositories. The module
`common/version` exposes them through `sonora/version.h` (functions over a
generated, private header rewritten at every build only when it changed).
The build id is `AAAAMMDD.<sha9>[-dirty]` from the commit's date, never the
clock's; without git the version is `0.0.0+unknown` and the build goes on.
The distribution channel is the compile-time `SONORA_CHANNEL` (`deb`,
`windows`, `image`, `dev`, `tgz`; default `dev`), never guessed at run time.
On the wire, `about.get` (protocol 112, capability `about`) answers Ok with
`encode_about_info()` text: version, build id, commit date, channel,
protocol, licence, and the image's build id where there is one. The About
window shows the engine's beside the interface's own.

## Context

The version lived in three places (`cmake/SonoraPackaging.cmake`,
`tools/build-iso.sh`'s `stamp_build_id`, `tools/package-plugins.sh`), with
no build id in the application at all. The owner asked for an About window
(version, build, date, licence) and for updates; both need one answer to
"what is installed", and the interface and engine are separate processes
that a half-finished update can leave at different builds.

## Decision

1. **Formula.** Version: `SONORA_VERSION` when given, else
   `git describe --tags --always --match 'v[0-9]*'` mapped as
   `SonoraPackaging.cmake` already does (`v1.2.3-4-gabc` to `1.2.3+4.gabc`,
   untagged `0.0.1+<time>.g<sha9>`, see the amendment below), else
   `0.0.0+unknown`. Build id:
   `git log -1 --format=%cd --date=format:%Y%m%d` + `.` +
   `rev-parse --short=9`, `-dirty` when `git status --porcelain` is not
   empty (whole tree; `tools/build-id.sh -- PATH...` narrows it, as the ISO
   does today). Commit date: the same date as `AAAA-MM-DD`.
2. **CMake is the reference; the script follows.** `SonoraVersion.cmake`
   runs in script mode too (`cmake -P`), which is how the build stamps the
   header and how `common/version/tests/test-build-id.sh` compares it with
   `tools/build-id.sh` on a scratch repository (no commit, untagged, dirty,
   tagged, past a tag, explicit version, no repository) and on the
   checkout itself.
3. **`common/version`.** `sonora/version.h` declares `version()`,
   `build_id()`, `commit_date()`, `channel()` and the constants
   `kProductName`, `kLicenseSpdx` (`GPL-3.0-or-later`). The values sit in a
   generated header only `version.cpp` includes, rewritten by a custom
   target at every build when, and only when, it changed: a commit
   recompiles one file. Neutral: standard C++ only, links nothing.
4. **Channel.** Cache variable `SONORA_CHANNEL`, checked at configure time.
   CPack, the Windows setup and the ISO set it in PR 2.
5. **`about.get`** (`contracts/api/include/sonora/api/about.h`). No target,
   no argument (an argument is Failed). Ok's message is line-based
   `key=value` text, first line `about.info=1`, then `version`, `build_id`,
   `commit_date`, `channel`, `protocol`, `license`, `image_build_id`. A
   decoder ignores keys it does not know, so a field can be added with the
   format number and no protocol bump; it refuses a known key twice or
   missing, a control byte or `=`, a field over 64 bytes, a text over 1 KiB,
   an unknown channel and protocol 0. The contract carries strings only; it
   does not read `common/version` (contracts depend on `common/base` only).
6. **Fake and conformance.** `FakeEngine` answers `about.get` from
   `Config::about` (default `fake_about_info()`) with Hello's protocol, when
   `Config::capabilities` holds `about`; not by default, so the fake keeps
   announcing what the engine does until PR 2 lands the handler.
   `conformance::check_about()` is in `run()` and skips, saying so, when
   Hello does not announce the capability.

### Amendment, 2026-12-07: untagged versions are ordered

Untagged builds were `0.0.0+g<sha>`, so `apt` ranked them by commit hash and
called a newer build a downgrade. They are now
`0.0.1+<AAAAMMDDhhmmss>.g<sha9>`, the committer time of `HEAD` in UTC (not the
clock: one commit, one version). The 14 digits are contiguous so that dpkg
compares them as one number, above `0.0.0+g<anything>` and above the
hand-repacked `0.0.1+20261207.g2a9566f35`. Consequences: the first release
tag must be `v0.0.2` or higher; order follows committer time, so it holds
along `main`, not between unrelated branches; the update check ignores build
metadata, as before, and reads every untagged build as 0.0.1.

## Rationale

A function boundary instead of `constexpr` strings in the public header:
every commit would otherwise recompile every includer, and the micro
build's cache would miss across the whole tree. Text instead of a binary
message: one more wire type for seven strings is more code to keep than a
small line format, and the reply's message already carries such text
(`mix.features`, `agent.command`).

## Consequences

- PR 2 (version + About): the engine answers `about.get` on its control
  thread from `sonora::version` and `image_build_id()`, adds `about` to its
  capabilities (and the fake's default then follows, `test_control`'s list
  too); `SonoraPackaging.cmake` includes `SonoraVersion.cmake` instead of
  its copy; `build-iso.sh` and `package-plugins.sh` call
  `tools/build-id.sh`; CPack/ISO/setup set `SONORA_CHANNEL`.
- Nothing is added to `Session::process()`.
- A dirty build says so in its build id, which changes the image's plugin
  cache key (ADR-0012), as it does today.

## Alternatives rejected

- Build id from the clock: two builds of one commit would differ.
- Guessing the channel from the install path: wrong in a relocated tree,
  and a wrong channel picks the wrong updater.
- A version event pushed after Hello: the window asks only when opened;
  a command is enough.

## Unverified

- The MSVC portable job: `common/version` and `common/update` are not yet in
  `sonora_portable` (its list lives in `plugins/native/CMakeLists.txt`, the
  plugin squad's); asked as a follow-up.
- A shallow CI clone without tags takes the untagged form, even past a
  release tag.
