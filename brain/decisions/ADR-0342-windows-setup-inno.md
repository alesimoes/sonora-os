# ADR-0342: Sonora Setup for Windows (Inno Setup)

- Status: Accepted
- Date: 2026-11-21
- Plan: `planning/plans/release.windows_installer.md`
- Amends: none. Respects ADR-0008 (section 6: no `windows` platform until a
  Windows ADR), ADR-0011 (no brands, CPU classes), ADR-0328 (no model weights)
- Protocol: none (no header, wire or format change)

## Summary

"Sonora Setup for Windows" is one `sonora-setup-<version>-windows-x64.exe`
built with **Inno Setup 6**. It installs only what works on Windows today:
the native **VST3 plugins**, the **Stick Writer** (`tools/write-usb.ps1`, with
a Start menu shortcut) and an optional **WSL preview** (off by default,
labelled "audio interface over USB/IP does not stream yet"). The native
engine and UI are **not** in it: they are a later item,
`release.windows_native_app`, that waits for a Windows ADR (ADR-0008 section
6) and a written record of the ASIO SDK licence. Install is per-machine by
default, per-user by choice; the fixed `AppId`
`{4C614FFE-B1EC-47A2-A4DD-01861C12E2AC}` never changes, so a newer setup
upgrades in place; uninstall removes only installed files, never
`%APPDATA%\Sonora`, sessions or the WSL distro. Plugins use the static C
runtime (`/MT`), so no redistributable ships. The setup is unsigned for now
(SmartScreen warning documented; a `SignTool` hook turns on only when a CI
secret exists). It carries GPL-3.0 and third-party notices and no model
weights. Verified by a silent install/upgrade/uninstall smoke test in the
nightly Windows job.

## Context

The owner asked for a Windows installer. Facts on main (2026-11-21): there is
no native engine on Windows (`SONORA_PLATFORM=windows` is a configure-time
`FATAL_ERROR`; no ASIO or WASAPI backend; `engine/app` uses `mlockall` and
`SIGHUP`). The Qt UI builds under MSVC but has no engine to talk to. What does
work: `tools/package-plugins.ps1` builds VST3 bundles, `tools/write-usb.ps1`
writes the stick, `tools/dev-wsl.ps1` runs the engine and UI in WSL2. The
product's first promise is never losing a take; a Windows app that looks like
a DAW and cannot record would break it.

## Decision

- **D1 Scope.** The setup delivers three components: Plugins (VST3, on),
  Stick Writer (on), WSL preview (off). Nothing else. The engine and UI join
  as a component when `release.windows_native_app` lands. Plugins install to
  `%CommonProgramFiles%\VST3\Sonora\`; no LV2, no AAX (owner, 2026-11-10);
  EXPERIMENTAL or over-CPU-class processors stay out (ADR-0011 section 3.5).
- **D2 Technology.** Inno Setup 6, script `packaging/windows/sonora.iss`,
  compiled by `ISCC.exe` in CI (installed in the job with a pinned
  `choco install innosetup`; the runner image is not relied on).
- **D3 Scope of install.** Per-machine by default (VST3's standard path is
  under Program Files). `PrivilegesRequiredOverridesAllowed=dialog` lets the
  user pick per-user (`/CURRENTUSER`), plugins then go to
  `%LOCALAPPDATA%\Programs\Common\VST3`. Per-user is documented as
  host-dependent (whether a host scans that path is unverified).
- **D4 Identity.** `AppId={{4C614FFE-B1EC-47A2-A4DD-01861C12E2AC}`, fixed
  forever; `AppName=Sonora`; version from the git tag `vX.Y.Z` as in
  `tools/package.sh`, `0.0.0-dev+<sha>` otherwise. Output file
  `sonora-setup-<version>-windows-x64.exe` with a `.sha256` beside it.
- **D5 Upgrade and settings.** A newer setup upgrades in place (same
  `AppId`, one uninstall entry). The uninstaller removes only files it
  installed; it never touches `%APPDATA%\Sonora`, user sessions or the WSL
  distro (a session is a take; the distro holds user data).
- **D6 Runtimes.** Plugins link the static CRT
  (`CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`, `/MT`), so no VC++
  redistributable is shipped. If a dependency refuses `/MT`, bundle
  `vc_redist.x64.exe` instead and amend this ADR. No Qt runtime and no
  `windeployqt` until the native app item.
- **D7 Signing.** Unsigned for now; `docs/windows-install.md` documents the
  SmartScreen "unknown publisher" step. The `.iss` has a `SignTool` hook
  enabled only when a CI secret provides the certificate; secrets are never
  in the repo. Buying a certificate is an owner decision and does not block
  this item.
- **D8 Licences.** The wizard licence page is `LICENSE` (GPL-3.0);
  `THIRD-PARTY-NOTICES.txt` lists DPF (ISC; the plugins use DPF's own VST3
  files, no part of Steinberg's VST3 SDK is used or shipped) and the statically
  linked C runtime (Qt is not shipped). No model weights of any kind, so ADR-0328's non-commercial
  weights cannot ship through this installer.
- **Out of scope.** Native engine and UI, ASIO and WASAPI, AAX, LV2 on
  Windows, `.sonora` file associations (added with the native app), MSIX and
  the Store, certificate purchase, auto-update, ARM64, model weights.

## Rationale

The installer must not promise more than the platform does: shipping the
working parts now gives Windows users plugins and the way to the appliance
(the stick) at once, and keeps the native app honest behind its ADR. Inno
Setup gives per-machine and per-user modes, silent switches for the smoke
test, an `AppId` upgrade path and a `SignTool` directive from a plain text
script and one free compiler. Static CRT removes a prerequisite that would
otherwise fail on a clean machine. Leaving user data out of uninstall follows
the product rule that losing user data is the worst outcome.

## Consequences

- Cost later: when the native app arrives the `.iss` gains a component, file
  associations and the Qt runtime; the `AppId` and layout here must not move.
- Unsigned downloads show SmartScreen warnings until the owner buys a
  certificate; reputation builds slowly even then.
- A new CI burden: `windows-setup` nightly job and a `windows` job in
  `desktop-packages.yml`. The setup cannot be run on the Linux dev host, so
  the first green nightly is the evidence; until then it is unverified.
- `package-plugins.ps1` gains `-StageDir`; its zip file list must not change.
- The WSL preview inherits the limits of `devenv.wsl` (USB audio does not
  stream) and says so in its shortcut label.

## Alternatives rejected

- **WiX / MSI**: heavier toolchain and authoring cost for a few-file product.
  Reconsider only if enterprise GPO deployment is requested.
- **NSIS**: same capability, script language more error-prone.
- **MSIX**: needs a signing certificate even to sideload, and its sandboxed
  paths break VST3 installation.
- **Plain zip** (what `package-plugins.ps1` already makes): no uninstall, no
  Start menu, no upgrade.
- **Ship a UI-only or native build now**: a DAW that cannot record on Windows
  breaks the first promise; ADR-0008 forbids the platform until its ADR.
- **Bundle `vc_redist.x64.exe` by default**: an extra installer and reboot
  risk; kept only as the fallback in D6.

## Unverified

- Inno Setup 6 on the current `windows-latest` image: assumed absent, so
  installed pinned in the job. Settled by the first nightly log.
- Plugin build under `/MT` with every dependency: settled by slice B's CI
  build; fall back per D6 if it fails.
- VST3 SDK licence option: moot, the repo vendors DPF (ISC) and no VST3 SDK
  (see `plugins/native/format/third_party/dpf/LICENSING.md`); the MSVC runtime
  and Inno Setup stub wording in the notices stay unreviewed.
- Whether common Windows hosts scan the per-user VST3 path: needs a check in
  two or three hosts on the owner's Windows laptop.
- Physical stick write and SmartScreen pass: owner FINAL-ACCEPTANCE line.
- The ASIO SDK licence against GPL-3.0 (gates the native app, not this item):
  handed to the researcher.
