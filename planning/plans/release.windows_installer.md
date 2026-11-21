# Plan: release.windows_installer - Sonora setup for Windows (plugins, stick writer, WSL route)

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-21
Owner request (2026-11-21): "put agents on the Windows installer".
Item id: `release.windows_installer` is not yet in `planning/progress.json`;
the coordinator adds it (an implementer never runs `progress.sh set`).

## 0. What exists for Windows today (facts, 2026-11-21, origin/main f05f88d49)

| Piece | State | Evidence |
|---|---|---|
| Native engine on Windows | **Does not exist.** `SONORA_PLATFORM=windows` is a configure-time `FATAL_ERROR` (root `CMakeLists.txt` l.35) until a Windows ADR exists (ADR-0008 §6). No `drivers/asio`, no WASAPI backend, no Windows entry layer; `engine/app` uses `mlockall`/`SIGHUP`. | ADR-0008 §6; `brain/research/2026-11-10-running-sonora-on-windows-wsl.md` "Why not native Windows" |
| Windows audio API | Decided by the owner: ASIO (ADR-0008 decision 2); SDK licence vs GPL-3.0 unverified; WASAPI exclusive is the recorded fallback. RT scheduling (MMCSS), `VirtualLock`, M7 named pipes: all open (ADR-0008 §6 items 1-4). | ADR-0008 §6 |
| Portable CI job | Nightly only (not the PR gate, ADR-0061): `nightly.yml` l.~124 `portable`, MSVC on `windows-latest`, `SONORA_PLATFORM=neutral`, builds `sonora_portable` (common/json, dsp, platform stubs, audiofile, plugins/native) and runs `ctest -R "dsp_\|native_"`; then Qt 6.8.2 via aqt and `sonora_portable_ui` with `ctest -L ui` offscreen. | `architecture.portability.ci_windows`, `ci_qt_windows` done (PR #211, #823, ADR-0071) |
| Qt UI on Windows | Builds and its tests pass under MSVC; it has no engine to talk to on Windows (falls back to the fake engine). | same |
| Native plugins for Windows | `tools/package-plugins.ps1` builds VST3 bundles with MSVC into `sonora-plugins-<version>-windows-x64.zip` (no LV2 on Windows; LV2+VST3 on Linux via `package-plugins.sh`). EXPERIMENTAL / over-CPU-class processors are not packaged (ADR-0011 §3.5). Not built by any CI release job today. No AAX (owner, 2026-11-10). | `tools/package-plugins.ps1` header |
| Desktop packages | Linux only: `tools/package.sh` (.deb, .tar.gz), `desktop-packages.yml` + `release-packages.yml` (ubuntu-24.04, checksums, `gh release upload`). | `planning/plans/tools-package-sh.md` |
| Stick writer | `tools/write-usb.ps1` (PowerShell 5.1), tested against fake disks in the nightly Windows job; physical write is a FINAL-ACCEPTANCE line. | `system.usb.windows` (doing, PR #294) |
| WSL route | `tools/dev-wsl.ps1` / `dev-wsl.sh` (WSL2 Debian trixie + WSLg; UI and engine run), `tools/umc-wsl.ps1` (usbipd attach; the interface attaches but does not stream). | `devenv.wsl` (doing), `brain/research/2026-11-10-running-sonora-on-windows-wsl.md` |
| `tools/windows-utf8.manifest` | UTF-8 active code page manifest for MSVC executables. | ADR-0008 §6 item 5 |
| yabridge | Linux side: running Windows VSTs inside Sonora on Linux. Not part of a Windows installer. | `plugins.formats.yabridge` |
| OS installer | ADR-0032 / ADR-0100: our own thin installer of the *Linux image* to disk. Unrelated to a Windows setup program. | ADR-0032, ADR-0100 |

## 1. Goal and user experience  (architect)

**Decision D1 - what "the Windows installer" is (default taken).** A native
Windows build of Sonora (engine + UI) cannot ship: the engine's audio path,
RT scheduling and process split are not ported, and ADR-0008 forbids the
`windows` platform until a Windows ADR settles the ASIO licence. A UI-only
install would show a DAW that cannot record, which breaks the product's first
promise (never lose a take: here, never pretend to record). So the installer
is **"Sonora Setup for Windows"**, a single signed-later `.exe` that installs
what really works on Windows today:

1. **Sonora native plugins (VST3)** into `%CommonProgramFiles%\VST3\Sonora\`
   for use in other Windows hosts (the plugin product, owner 2026-11-05).
2. **Sonora Stick Writer**: `write-usb.ps1` with a Start-menu shortcut that
   verifies a downloaded image's sidecar and writes the stick (the appliance route,
   the real way to record).
3. **Sonora on WSL (optional component, unchecked by default)**: `dev-wsl.ps1`
   and `umc-wsl.ps1` with a Start-menu shortcut, labelled "preview: audio
   interface over USB/IP does not stream yet".

The native app (engine + Qt UI, ASIO) is a **separate later item**
(`release.windows_native_app`, gated on a Windows ADR and the ASIO licence
record); this plan only leaves the installer ready to take it as a component.

Flow: download `sonora-setup-<version>-windows-x64.exe` from the GitHub
release -> SmartScreen "unknown publisher" (documented) -> wizard: licence
(GPL-3.0 + third-party notices), components (Plugins [on], Stick Writer [on],
WSL preview [off]) -> install -> Start menu "Sonora" folder -> uninstall from
Settings > Apps. Re-running a newer setup upgrades in place.

Out of scope: native engine/UI on Windows, ASIO/WASAPI, AAX (owner, no),
LV2 on Windows, `.sonora` file associations (no Windows app opens them yet;
added with the native app), MSIX/Store, code signing certificate purchase,
auto-update, ARM64, model weights of any kind.
Acceptance: the CI smoke test of section 7 passes; the owner's FINAL-ACCEPTANCE
line in section 8.

## 2. Design  (visual-designer)
N/A - the wizard is the installer tool's stock UI; only a 164x314 and 55x58
wizard bitmap from the existing Sonora logo assets (original, no brands,
ADR-0011). Done inside slice B, no designer slice.

## 3. Contracts and integrations  (architect + owner engineer)
No headers, wire, protocol or session format change. The contract is the
**installer layout and identity**, recorded in ADR-0342 (slice A, travels
with the code in the one PR):
- **D2 technology: Inno Setup 6** (free, scriptable `.iss`, `ISCC.exe` in CI,
  per-machine and per-user, `/VERYSILENT /SUPPRESSMSGBOXES /LOG` for the smoke
  test, `SignTool=` directive for later signing, upgrade in place by a fixed
  `AppId` GUID). Rejected: WiX/MSI (heavier toolchain and authoring cost for a
  few-file product; reconsider only if enterprise GPO deployment is asked),
  NSIS (script language more error-prone, same capability), MSIX (needs a
  signing cert even to sideload, sandboxed paths break VST3 install), plain
  zip (exists already for plugins; no uninstall, no Start menu).
- **D3 scope: per-machine** (admin; VST3's standard path is under Program
  Files). `PrivilegesRequiredOverridesAllowed=dialog` lets a user choose
  per-user, installing VST3 to `%LOCALAPPDATA%\Programs\Common\VST3`.
- **D4 identity**: `AppId` fixed GUID chosen in slice A and never changed;
  `AppName=Sonora`; version from the same source as `tools/package.sh`
  (git tag `vX.Y.Z`, `0.0.0-dev+<sha>` otherwise).
- **D5 upgrade/settings**: upgrade in place; the uninstaller removes only
  installed files, never `%APPDATA%\Sonora`, user sessions or the WSL distro.
- **D6 runtimes**: VST3 bundles link the static CRT (`/MT`) so no VC++
  redistributable is shipped; if the plugin build uses `/MD`, slice B switches
  the plugin-only build to `/MT` or bundles `vc_redist.x64.exe` (default:
  `/MT`). No Qt runtime and no `windeployqt` until the native app item.
- **D7 signing**: unsigned for now, SmartScreen warning documented in
  `docs/windows-install.md`; the `.iss` carries a `SignTool` hook enabled only
  when a CI secret exists. Secrets never in the repo.
- **D8 licences**: `LICENSE` (GPL-3.0) as the wizard licence page plus
  `THIRD-PARTY-NOTICES.txt` (VST3 SDK under its GPLv3 option, Qt not shipped);
  no model weights at all, so ADR-0328's non-commercial weights cannot ship.
Deliverables / paths: `brain/decisions/ADR-0342-windows-setup-inno.md`, `brain/INDEX.md` line.
Reserved numbers (ADR, protocol, format): ADR-0342 (next free on origin/main
and open PRs, checked 2026-11-21); no protocol, no format.
Acceptance: `tools/pre-pr.sh` ADR check clean; ADR has Context, Decision,
Rationale, Consequences, Alternatives rejected, Unverified.

## 4. DAW core  (rt-engineer)
N/A - no engine code ships on Windows in this item (D1).

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
No processor change. `tools/package-plugins.ps1` gains `-StageDir` so the
installer consumes the staged VST3 tree instead of the zip (slice B).
Acceptance: the zip output is unchanged byte-for-byte in file list.

## 6. UI  (ui-engineer)
N/A - no Sonora UI is installed (D1).

## 7. Tests  (tester)
- `tools/test-windows-setup.ps1` (PowerShell 5.1), run in CI on
  `windows-latest`: silent per-machine install (`/VERYSILENT /LOG`), assert
  files in `%CommonProgramFiles%\VST3\Sonora\*.vst3`, Start-menu shortcuts,
  uninstall registry key with the version; silent upgrade over the same
  version + 0.0.1 keeps one uninstall entry; silent uninstall removes every
  installed file and leaves a planted `%APPDATA%\Sonora\keep.txt`; per-user
  install (`/CURRENTUSER`) path.
- No wall-clock waits: wait on `Start-Process -Wait` exit codes.
Deliverables / paths: `tools/test-windows-setup.ps1`, job in
`.github/workflows/nightly.yml` (`windows-setup`, after `portable`) and a
`windows` job in `desktop-packages.yml` that builds the setup and attaches it
with its `.sha256` through `release-packages.yml`.
Acceptance: the nightly `windows-setup` job green on main (run id in the PR
follow-up); the PR itself states it cannot run locally (owner host is Linux)
and lists the job as unverified until the first nightly.

## 8. QA  (tester)
- CI: the smoke test above is the QA run.
- FINAL-ACCEPTANCE (owner, Windows laptop): download the release `.exe`,
  verify the `.sha256`, pass SmartScreen, install, load one Sonora VST3 in a
  free Windows host, open Stick Writer from the Start menu, upgrade with the
  next release, uninstall. Not a wait: the item closes on CI; this line is
  the human check.

## 9. Quality checks
No RT code, no sanitizers, no rt-safety-auditor. Code review: shellcheck for
any `.sh`, PowerShell 5.1 pitfalls (one-element arrays `@(...)`), no secret or
absolute owner path in the `.iss`, no brand/artist name (ADR-0011). Files
under ~500 lines. Docs: `docs/windows-install.md`, README download line.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `build-lock-and-machine.md`. Nothing runs locally for
Windows; never claim the CI job passes before a nightly shows it.

## 11. Dependencies and order
No contract PR needed (no headers or wire): slice A's ADR travels in the same
single PR. A -> (B, C in parallel) -> D -> integrator -> one PR.

| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A. ADR-0342 + INDEX line | architect | S | med | sonnet | `win-setup/adr` | origin/main | `brain/decisions/ADR-0342-windows-setup-inno.md`, `brain/INDEX.md` |
| B. Installer definition: `.iss`, `tools/package-windows-setup.ps1`, `-StageDir` in `package-plugins.ps1`, `/MT`, notices, bitmaps | release-engineer | M | med | sonnet | `win-setup/iss` | A | `packaging/windows/sonora.iss`, `packaging/windows/THIRD-PARTY-NOTICES.txt`, `tools/package-windows-setup.ps1`, `tools/package-plugins.ps1` |
| C. Smoke test script | tester | M | med | sonnet | `win-setup/test` | A | `tools/test-windows-setup.ps1` |
| D. CI: nightly `windows-setup` job + `desktop-packages.yml` windows job + release attach with checksum | distro-engineer | M | high (CI/build) | opus | `win-setup/ci` | B, C | `.github/workflows/nightly.yml`, `desktop-packages.yml`, `release-packages.yml` |
| E. Docs: install, SmartScreen, uninstall, what is not on Windows | release-engineer | S | low | haiku | `win-setup/docs` | B | `docs/windows-install.md`, `README.md` |

Integrator: release-engineer (slice B's agent) merges A, C, D, E into `feat/release-windows-installer`.
Single PR title: `release: Sonora Setup for Windows - plugins, stick writer, WSL preview (ADR-0342)`

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Is Inno Setup 6 preinstalled on the current `windows-latest` image (2025)? Unverified. | Install it in the job with `choco install innosetup --no-progress` pinned to a version; do not rely on the image. |
| Plugin build uses `/MD` (needs VC++ redist)? Unverified. | Build the plugin-only tree with `CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`; fall back to bundling `vc_redist.x64.exe` if a dependency refuses `/MT`. |
| VST3 SDK licence choice recorded? | Use the GPLv3 option, note it in THIRD-PARTY-NOTICES; researcher confirms against the SDK in-tree. |
| Should the native app wait for this item? | No: separate item `release.windows_native_app`, gated on the Windows ADR (ADR-0008 §6) and the ASIO licence record (researcher). |
| Does the per-user VST3 path get scanned by common Windows hosts? Unverified. | Default per-machine; per-user is an opt-in, documented as host-dependent. |
| Signing | Unsigned; `SignTool` hook wired behind a secret; owner decides on a certificate later (waits on the owner, not on this item). |
| Stick Writer image source | It writes a local `.img` the user picked (current `write-usb.ps1` behaviour); download inside the tool is a follow-up. |

## 13. Done =
- [ ] contract PR merged - N/A, no contract (ADR travels with the code)
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (nightly run id in the PR follow-up)
- [ ] QA scenarios of section 8 done (owner FINAL-ACCEPTANCE line recorded)
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
