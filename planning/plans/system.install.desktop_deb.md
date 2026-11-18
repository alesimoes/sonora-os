# Plan: system.install.desktop_deb - SonoraOS on an existing Debian/Ubuntu desktop (.deb + install.sh)

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-18
Owner request (2026-11-18): "crie o instalador" for people who do not boot the ISO.

## How this differs from the ISO installer (system.install.*)
`system.install.installer` / ADR-0032 partitions a disk and copies the live
image; the machine *is* SonoraOS. This plan installs the DAW onto a desktop
the user already runs: no partitioning, no bootloader, no kernel or sysctl
tuning, no `sonora` account. It only installs files and grants the RT
privileges the ISO already bakes in (`audio-stack/limits-audio.conf`). Nothing
of the ISO path is changed or reused except that one limits file, which stays
single-sourced in `audio-stack/`.

## 1. Goal and user experience  (architect)
1. User downloads `sonora_<ver>_amd64.deb`, runs `sudo apt install ./sonora_<ver>_amd64.deb`.
2. apt pulls Qt, PipeWire, pipewire-jack. postinst installs
   `/etc/security/limits.d/95-sonora-audio.conf`, adds `$SUDO_USER` (the person
   who ran sudo) to group `audio`, and prints: "Log out and back in (or reboot)
   so memlock/rtprio take effect. Then start Sonora from the menu."
3. User starts "Sonora" from the desktop menu (`/usr/bin/sonora`, the launcher).
4. Launcher first-run check: if `ulimit -l` is not `unlimited`, or the user is
   not in `audio`, or `ulimit -r` < 95, it refuses to start the engine for
   recording and shows (terminal + `notify-send`/Qt dialog if present) the exact
   fix: `sudo usermod -aG audio $USER`, then log out/in; if the limits file is
   missing, `sudo dpkg-reconfigure sonora` (or `sudo ./install.sh`). An explicit
   `sonora --no-memlock` keeps today's dev behaviour (warns, banner "not for
   recording"). Fail loud at start-up beats xruns during a take.
5. Other distros: `sudo ./install.sh` from the release tarball does the same
   steps into `/usr/local` (`--prefix`), `sudo ./install.sh --uninstall` reverts.
6. `apt remove sonora` removes binaries; `apt purge sonora` also removes the
   limits file. Group membership and `~/` sessions are never touched.

Out of scope: ISO install, kernel/RT kernel, sysctl, PipeWire config overrides
in `/etc` (the user's PipeWire config is left as is; a system PipeWire
drop-in is a later item), apt repository, signing, arm64, Flatpak/Snap.
Acceptance: QA scenarios in section 8 pass in containers.

## 2. Design  (visual-designer)
N/A - no new screen. Desktop entry uses the existing app icon (if none is in
the tree, the ui-engineer slice exports the current logo SVG to
`ui/qt/resources/sonora.svg`; no new artwork). The first-run warning reuses a
plain QMessageBox text; no faceplate.

## 3. Contracts and integrations  (architect + build engineer)
No headers, wire, protocol or session format change. No protocol version.
The contract here is the **install layout**, fixed by ADR-0290 below:
| Path (prefix `/usr`) | Contents |
|---|---|
| `bin/sonora` | launcher (from `tools/run-sonora.sh` logic, installed form) |
| `bin/sonora-engine`, `bin/sonora-ui`, `bin/sonora-ctl` | apps |
| `lib/sonora/sonora-plugin-host` | helper, not on PATH |
| `lib/lv2/*.lv2` | native LV2 bundles (existing install rules of `plugins/native/format`) |
| `share/sonora/keymaps/*.json` | `keymaps/` |
| `share/sonora/audio-stack/limits-audio.conf` | source copy for postinst/install.sh |
| `share/applications/org.sonora.Sonora.desktop`, `share/icons/hicolor/scalable/apps/org.sonora.Sonora.svg` | menu |
| `/etc/security/limits.d/95-sonora-audio.conf` | written by postinst (not a dpkg conffile, so purge logic is ours and an admin edit is detected by checksum and left alone) |
Binaries find keymaps/plugin-host relative to their own path
(`<exe>/../share/sonora`, `<exe>/../lib/sonora`), never by hard-coded `/usr`,
so `install.sh --prefix /usr/local` works. If a binary currently hard-codes a
dev-tree path, the build slice adds the relative lookup (with the dev path as
fallback).
Reserved numbers: ADR-0290. No protocol, no format.
Contract PR: none separate - the layout is internal to this feature and nothing
else builds on it; ADR-0290 travels with the code in the single PR.

### ADR-0290 text (implementer commits as `brain/decisions/ADR-0290-desktop-install-deb-and-install-sh.md`)
```
# ADR-0290: Desktop install - a CPack .deb plus a thin install.sh

Status: accepted (2026-11-18)

## Summary
Outside the ISO, Sonora installs as one .deb built by CPack from CMake
install() rules (Debian 13, Ubuntu 24.04 LTS and current), and a thin
install.sh for other distros running the same steps. postinst grants the
audio-group RT limits from audio-stack/limits-audio.conf and adds only the
invoking user to `audio`. The launcher refuses to record when memlock is not
unlimited and says how to fix it.

## Context
The ISO ships RT limits and puts the user in `audio`. A desktop user has
neither: the owner hit memlock 8192 KiB and no `audio` group; the engine fell
back to --no-memlock (page faults on the audio thread = xruns). There was no
package, no install() rules, no install script.

## Decision
1. Format: one binary .deb `sonora` (amd64) via CPack DEB generator from the
   install() rules; same rules feed a tarball (CPack TGZ) carrying install.sh.
2. Layout as in the plan table (FHS, relocatable lookups relative to the exe).
3. postinst: copy limits file to /etc/security/limits.d/95-sonora-audio.conf
   unless an admin-modified one is present; `usermod -aG audio` for
   $SUDO_USER only if set, not root and existing; else for the single active
   logind seat user only if exactly one; otherwise print the command. Never
   loops over users. Prints the re-login notice.
4. postrm purge: remove the limits file if its checksum matches ours. Never
   removes group membership or user data.
5. Launcher check fails loud before the engine starts; --no-memlock is the
   explicit opt-out.
6. Packages build in nightly and on release tags, not in the PR micro gate.

## Rationale
Losing a take is the worst outcome; a silent --no-memlock is exactly that
risk. Debs are what our target users' apt already handles, including deps and
removal. CPack reuses the install() rules so one source of truth feeds the
.deb, the tarball and (later) the ISO.

## Consequences
- Every installed artefact needs an install() rule; new targets must add one.
- The limits file is single-sourced in audio-stack/.
- Group change needs re-login; we cannot avoid it, only say it.
- Depends pinned to distro package names; Ubuntu/Debian name drift handled by
  alternatives in Depends.

## Alternatives rejected
- install.sh only: no dependency resolution, no clean removal, users of
  Debian/Ubuntu expect apt.
- Flatpak/Snap: sandbox blocks rtprio/memlock and PipeWire JACK access needs
  portals we do not control; the RT guarantee is the product.
- Hand-written debian/ (dpkg-buildpackage): second source of file lists that
  drifts from CMake; needs Debian build infra; reconsider for an official
  Debian upload.
- Adding every user in /home to audio: silently edits other accounts.
- Shipping limits as a dpkg conffile: purge semantics fine but admin edits
  prompt on every upgrade; checksum-guarded file is simpler.

## Unverified
- Ubuntu 24.04 vs 25.10 package names for Qt6/pipewire-jack (measure: apt-cache
  policy in both containers, slice T).
- Whether Ubuntu's default `audio` group + pipewire's own rtkit already grants
  enough rtprio without limits.d (researcher: run engine with/without the file
  on stock Ubuntu desktop, report rtprio obtained and xrun counts).
```

## 4. DAW core  (rt-engineer)
N/A - no engine code change. Only the relative path lookup (build slice B) if a
hard-coded path is found; it runs at start-up, not on the audio thread.

## 5. Plugins, DSP, host
N/A - native LV2 install rules already exist (`tools/package-plugins.sh` uses
them); slice B only includes them in the component set. EXPERIMENTAL and
over-class processors stay excluded exactly as today.

## 6. UI  (ui-engineer)
Desktop entry + icon (slice D). If the launcher check fails and no terminal is
attached, the launcher shows the message with `notify-send` or
`sonora-ui --message` if that exists; default: `notify-send` when present,
else `zenity`/`kdialog` when present, else stderr only. No Qt code change.
Acceptance: `desktop-file-validate packaging/linux/org.sonora.Sonora.desktop`.

## 7. Tests  (tester)
All tests run as an unprivileged user on the host or inside throwaway
containers; never real sudo on the host.
- `tools/test-install-script.sh` (pure, like `tools/test-install-layout.sh`):
  runs `install.sh --prefix $TMP --root $TMP/root --dry-run`-free real copy
  into a temp DESTDIR with `SONORA_FAKE_USERMOD`/`SONORA_FAKE_ID` env hooks
  so usermod and group checks are fakes; asserts files, limits copy,
  SUDO_USER chosen, root skipped, other users untouched, uninstall/purge
  checksum logic.
- `tools/test-launcher-limits.sh` (pure): launcher with fake `ulimit`/`id`
  hooks (env `SONORA_LIMITS_PROBE` fake); asserts refusal text for memlock
  8192, missing group, and pass for unlimited; `--no-memlock` warns and runs a
  fake engine.
- `tools/test-deb-container.sh` (docker): `debian:trixie` and `ubuntu:24.04`;
  `apt install ./sonora_*.deb` as root inside the container with
  `SUDO_USER=tester` (a created user); asserts files, `id -nG tester` has
  audio, `/etc/security/limits.d/95-sonora-audio.conf` equals the source,
  `sonora-engine --version` runs, `apt purge` removes the limits file and
  keeps `/home/tester`. Also `lintian` run, reported (warnings non-fatal
  first release, errors fatal).
Labels: shell tests registered in ctest under label `packaging`
(add to the label function in root `CMakeLists.txt`); the docker one is not in
ctest (nightly job only).
Acceptance: `tools/test-install-script.sh && tools/test-launcher-limits.sh`
exit 0; `tools/test-deb-container.sh dist/sonora_*.deb` exit 0 (nightly).

## 8. QA  (tester)
1. Fresh trixie container: install, check postinst notice text, purge.
2. Ubuntu 24.04 container: same; check Depends resolve.
3. `apt install` without sudo context (`SUDO_USER` unset, no logind): prints
   the usermod command, adds nobody.
4. Admin-edited limits file: upgrade keeps it, purge keeps it.
5. Launcher on a host user with memlock 8192: refuses with the exact text.
6. Real desktop (owner machine, manual, unverified until done): install,
   re-login, record 10 min 16 tracks with no --no-memlock banner.

## 9. Quality checks
No RT path change: no RTSan/rt-safety-auditor needed. shellcheck on every
script (pre-pr). Files under 500 lines: split install.sh steps into
`packaging/linux/lib/*.sh` sourced by both postinst and install.sh (one source
for the usermod/limits logic). code-reviewer focus: postinst idempotence,
`set -e` behaviour on reinstall/upgrade, no edit of other users, purge
checksum. Docs: `docs/install-desktop.md` (new), README link.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `build-lock-and-machine.md`. Shell: POSIX sh for
maintainer scripts (dpkg runs them with /bin/sh), bash allowed in launcher.

## 11. Dependencies and order
No contract PR (see 3). Slices on sub-branches of `feat/desktop-deb`, one PR.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| B build: install() rules for engine/ui/ctl/plugin-host/keymaps/audio-stack, CPack DEB+TGZ config, Depends, relative lookups | build-engineer | L | high | opus | feat/desktop-deb-build | origin/main | `CMakeLists.txt`, `cmake/SonoraPackaging.cmake` (new), `engine/app/`, `ui/qt/`, `plugins/host/`, `engine/control/` (ctl) CMakeLists, path-lookup source if needed |
| P maintainer scripts + install.sh (shared lib) | build-engineer | M | high | opus | feat/desktop-deb-scripts | origin/main | `packaging/linux/{postinst,prerm,postrm,install.sh}`, `packaging/linux/lib/{limits,groups}.sh` |
| L launcher first-run limits check, installed form | build-engineer | M | med | sonnet | feat/desktop-deb-launcher | origin/main | `tools/run-sonora.sh`, `packaging/linux/sonora` (installed launcher sharing a sourced check `packaging/linux/lib/rtcheck.sh`) |
| D desktop entry, icon, docs | ui-engineer | S | low | haiku | feat/desktop-deb-desktop | origin/main | `packaging/linux/org.sonora.Sonora.desktop`, icon, `docs/install-desktop.md`, README |
| T tests (3 scripts + ctest label) | tester | M | med | sonnet | feat/desktop-deb-tests | after P, L | `tools/test-install-script.sh`, `tools/test-launcher-limits.sh`, `tools/test-deb-container.sh` |
| C CI: nightly + release-tag job builds .deb/.tgz, runs container test, uploads artefact | build-engineer | M | high | opus | feat/desktop-deb-ci | after B, T | `.github/workflows/nightly.yml`, `.github/workflows/release-packages.yml` (new) |
| A ADR-0290 + INDEX line | architect text, committed by integrator | S | low | haiku | in integrator branch | - | `brain/decisions/ADR-0290-desktop-install-deb-and-install-sh.md`, `brain/INDEX.md` |
Dispatch order: B, P, L, D in parallel -> T -> C -> integrator (A).
Integrator: `integrator` (sonnet), merges sub-branches into `feat/desktop-deb`,
runs `tools/test-install-script.sh`, `tools/test-launcher-limits.sh` and one
local `tools/build-slot.sh tools/test-deb-container.sh` (single build cycle).
Single PR title: `system.install.desktop_deb: .deb and install.sh for Debian/Ubuntu desktops (ADR-0290)`
CI: PR micro gate only runs the two pure shell tests (packaging label); the
.deb build + container test is nightly and on `v*` tags (ADR-0061: full builds
are nightly), never blocking a PR.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Which distros | Debian 13 trixie, Ubuntu 24.04 LTS; Ubuntu current tested best-effort in nightly matrix |
| Depends names | `libqt6core6t64 | libqt6core6`, `libqt6widgets6t64 | libqt6widgets6`, `qt6-qpa-plugins`, `pipewire`, `pipewire-jack`, `libjack-jackd2-0 | libjack0`, `libsndfile1`, `libnotify-bin` as Recommends; slice B confirms with `dpkg-shlibdeps` (CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON) and the container test |
| Package name/version | `sonora`, version from the root `project()`/git describe; one package, not split |
| Which user to add | `$SUDO_USER` (non-root, exists); else the single active logind user; else nobody, print the command |
| JACK vs pipewire-jack conflict | Depend on `pipewire-jack`; do not depend on `jackd2` (conflicts on desktops) |
| Limits file name | `95-sonora-audio.conf`, content byte-equal to `audio-stack/limits-audio.conf` |
| Ubuntu's `audio` group already used by pipewire rtkit | Keep the limits file; researcher measurement in ADR Unverified |
| Signing / apt repo | Not in this item; artefact attached to GitHub release, unsigned; waits on the owner |
| arm64 | Out of scope |
| install.sh default prefix | `/usr/local`; `--prefix` overridable; installs deps only by printing the apt/dnf/pacman hint, never auto-installs |
| Lintian warnings | Reported, not fatal in first release; errors fatal |

## 13. Done =
- [ ] every slice merged into `feat/desktop-deb` by the integrator
- [ ] section 7 tests pass (commands and output in the PR); container test run once locally via build-slot
- [ ] QA scenarios 1-5 done; 6 listed unverified until owner runs it
- [ ] ADR-0290 committed with the code; INDEX line
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
