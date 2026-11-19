# Plan: tools-package-sh - make the desktop .deb and .tar.gz from a checkout

Approved by: owner order 2026-11-19 ("crie tudo"). Grade S, risk med (a tool
script; touches no engine code and no CI workflow) -> pleno.

## 1. Goal and user experience  (architect)
`tools/package.sh` builds the same packages CI builds (ADR-0290,
`desktop-packages.yml`) on the owner's machine: `dist/sonora_*.deb`,
`dist/sonora_*.tar.gz`, `dist/SHA256SUMS`. `--with-deps` adds AAF/.ptx import
and the VST3 host. Out of scope: building in the trixie container, changing
the CPack rules, signing.
Acceptance: `tools/package.sh --help` prints the header; a missing tool or
dependency stops it with the apt line; a full run leaves the three files.

## 2. Design  (visual-designer)
N/A: no UI.

## 3. Contracts and integrations  (architect + owner engineer)
N/A: no contract, ADR or wire change. `build-pkg/` joins `.gitignore` (`dist/`
already was).

## 4. DAW core  (rt-engineer)
N/A.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A.

## 6. Interface  (ui-engineer)
N/A.

## 7. Drivers and hardware  (driver-engineer)
N/A.

## 8. Packaging and OS  (distro-engineer, release-engineer)
Script only; the install layout stays `cmake/SonoraPackaging.cmake`. Open
question, default taken: on a distro other than Debian trixie the package's
dependency list is that host's; the script says so and does not try a
container.

## 9. Harness and CI  (harness-engineer)
Uses `tools/build-slot.sh` for configure and build (one heavy job at a time).
CI is untouched.

## 10. Tests and QA  (tester)
shellcheck clean; `--help` and the unknown-option path run. The full build and
the produced files are unverified until someone runs it.

## 11. Docs  (researcher)
README's desktop section and `docs/install-desktop.md` point at the script.

## 12. Slices and grades
One slice: S, med, pleno.
