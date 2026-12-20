# Plan: system.install.file_association - double-clicking a .sonora session opens Sonora

Status: approved   (owner request 2026-12-20: "clicando na sessão já devia abrir o Sonora automático")
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-20
Builds on the layout of `system.install.desktop_deb` (ADR-0290); no ADR needed (see 3).

## 1. Goal and user experience  (architect)
Today (installed 0.0.1+20261220112838): no MIME package, so `*.sonora` is
`text/plain` and opens a text editor; the desktop entry has no `MimeType` and
`Exec=sonora` has no `%f`; `/usr/bin/sonora` rejects a positional path.
Flow after the fix: the user double-clicks `X.sonora` in the file manager ->
the desktop opens `sonora %f` -> the launcher starts engine + UI with
`--open X.sonora`. The file has its own type name ("Sonora session") and icon.
Terminal: `sonora [options] FILE.sonora` works the same (positional => `--open`).
Single instance (decision): Sonora already running => a second launch does NOT
start a second engine. The launcher sees a live engine socket, prints and shows
(`notify-send` if present) "Sonora is already running; close it or open the
session from File > Open", exits 0 and touches nothing. Rationale: the control
server accepts one interface (`control_socket_server.cpp`: "interfaces are
connected already; refusing another") and no "open in running UI" IPC exists;
building one is a follow-up (BACKLOG line), not this item.
Autosave interaction: unchanged. "Recover newer autosave on open" is the UI's
`--open` path; the launcher only forwards the path. Mentioned, not touched.
Owner 2026-12-20 ("o instalador precisa ter isso"): every installer carries the association (see 10). Out of scope: macOS, opening several files at once (the
first `.sonora` wins, extras ignored with a stderr note), a new session type.
Acceptance: after `apt install ./sonora.deb`, `xdg-mime query filetype X.sonora`
prints `application/x-sonora` and `xdg-mime query default application/x-sonora`
prints `org.sonora.Sonora.desktop`.

## 2. Design  (visual-designer)
N/A - no screen. The file-type icon reuses `org.sonora.Sonora.svg`
(`<icon name="application-x-sonora"/>` in the MIME XML; the same svg also
installed as `application-x-sonora.svg`, a copy, not a new drawing).

## 3. Contracts and integrations  (architect + build engineer)
No header, wire, protocol or session-format change; no ADR (a packaging detail
inside ADR-0290's layout; the single-instance default is recorded here and in
the launcher header). Reserved numbers: none (ADR numbers on main end at 0383).
Layout additions (prefix `/usr`):
| Path | Contents |
|---|---|
| `share/mime/packages/org.sonora.Sonora.xml` | `application/x-sonora`, `<glob pattern="*.sonora"/>`, `<sub-class-of type="text/plain"/>` (it is text/JSON today; keeps text tools working), `<comment>Sonora session</comment>` + pt-BR, `<icon name="application-x-sonora"/>` |
| `share/applications/org.sonora.Sonora.desktop` | add `MimeType=application/x-sonora;`, `Exec=sonora %f` (keep `Exec` a bare name, as now) |
| `share/icons/hicolor/scalable/mimetypes/application-x-sonora.svg` | icon |
Launcher (`packaging/linux/sonora`): in the option loop a non-option argument
`*.sonora` (file or directory session folder, per ADR-0018) sets `open_path`
(absolute-ized with `readlink -f`) and appends `--open <path>` to `ui_args`
before any `--` args; a second positional or a nonexistent path => exit 2 with
a message; `--help` text updated. Single-instance check runs after parsing and
before the rtcheck/engine start: socket `$runtime/sonora/engine.sock` exists
AND answers (a connect probe behind a `SONORA_PROBE` seam so tests inject a fake; default `sonora-ctl` ping); a stale socket file is removed
and startup continues.
Acceptance: `desktop-file-validate`, `xmllint --noout` + `update-mime-database`
on a temp dir succeed; launcher test below.

## 4. DAW core  (rt-engineer)
N/A - no engine or RT change; the engine is started with the same arguments.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - none.

## 6. UI  (ui-engineer)
N/A - `sonora-ui --open FILE` already exists (`ui/qt/src/main.cpp`).

## 7. Tests  (tester)
Pure shell, no sudo, label `packaging` (extend the `foreach` in root
`CMakeLists.txt`, ~line 166), fake engine/UI via the existing
`SONORA_ENGINE` / `SONORA_UI` overrides:
- `tools/test-launcher-open.sh`: `sonora X.sonora` => fake UI argv has
  `--open <abs path>`; `sonora --backend fake -- --demo X.sonora` unchanged;
  two positionals => exit 2; missing file => exit 2; live fake socket => exit 0,
  fake engine never started, message printed; stale socket => starts normally.
- `tools/test-mime-package.sh`: `xmllint --noout` the XML; `update-mime-database`
  into a temp `XDG_DATA_DIRS`, then `xdg-mime query filetype` / `shared-mime-info`
  glob check = `application/x-sonora` (SKIP 77 if the tools are absent);
  `desktop-file-validate` on the `.desktop` (SKIP 77 if absent, but CI image
  installs `desktop-file-utils`); assert `MimeType=` and `Exec=sonora %f`.
- Extend the deb layout test (`tools/test-deb-container.sh`, nightly, and the
  layout list in `test-install-script.sh`): the three new files are in the .deb
  and under `--prefix`.
- postinst/postrm test: fake `update-mime-database` / `update-desktop-database`
  on PATH record calls; missing tools => still exit 0.
Acceptance: `ctest -L packaging` green through `tools/micro-build.sh`.

## 8. QA  (tester)
Container: install the .deb, `xdg-mime query filetype`, `gio mime` default,
`gtk-launch org.sonora.Sonora x.sonora` with the fake backend. Hardware step
(owner): double-click in the real file manager; then remove the per-user
workaround (`~/.local/share/mime/packages/application-x-sonora.xml`,
`~/.local/share/applications/org.sonora.Sonora.open.desktop`, then
`update-mime-database ~/.local/share/mime`) so the packaged one is what is
tested. Unverified until then: behaviour of each file manager; that the
`sub-class-of text/plain` does not let a text editor win default (the desktop
default lookup prefers the exact type; owner run settles it).

## 9. Quality checks
No sanitizers (shell + data). shellcheck as CI runs it; files < 500 lines
(launcher is ~110); exec bits on new `tools/*.sh`. Docs: launcher header
usage, `docs/` install page one line, ADR-0290 untouched.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md` (no sleeps: the
socket probe is a seam, tests give a fake), `gates-and-checks.md`.
Windows (owner 2026-12-20, no longer N/A): `packaging/windows/sonora.iss` gets
`ChangesAssociations=yes`, a default-on task `associate` and `[Registry]` keys
under HKA: `.sonora` -> ProgID `Sonora.Session` (`uninsdeletekey`), DefaultIcon
`{app}\sonora.ico`, `shell\open\command` through `{app}\sonora-open.ps1 "%1"`.
The Windows setup ships no Sonora application (ADR-0342), so the script starts
`sonora-ui.exe --open` when one sits beside it and otherwise shows a notice.
Check: `tools/test-installer-association.sh` (static, label packaging); running
the registry change and the Explorer double-click is unverified (no Windows
here). Bootable ISO: it does not install the .deb (binaries staged under
`/usr/local/bin`, kiosk session, no file manager), so it gets no association;
noted in the PR. Portable tarball (`install.sh --prefix`): installs the same
files; MIME database refresh is `update-mime-database <prefix>/share/mime`
only when the prefix is `/usr` or `/usr/local`, else a printed hint.
Single-instance probe deviates from "sonora-ctl ping": the control server
refuses a second interface, so the default probe is a bare connect (python3);
only a refused connection counts as stale.

## 11. Dependencies and order
One slice, one PR, no contract PR (nothing else builds on it).
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A: MIME xml, desktop entry, icon copy, CMake/CPack install rules, postinst/postrm hooks, install.sh, launcher positional + single instance, tests | build engineer | M | med | sonnet (pleno) | feat/file-association | origin/main | `packaging/linux/*`, `packaging/CMake*`/root `CMakeLists.txt` install + test rules, `tools/test-launcher-open.sh`, `tools/test-mime-package.sh` |
Risk is med, not high: packaging of one feature; a mistake leaves Sonora
launchable (postinst hooks are best effort `|| true`, as `sonora_limits_install`
already is, and must never fail the configure). Not on the RT path.
Hooks: postinst `configure` runs `update-mime-database /usr/share/mime` and
`update-desktop-database -q` when the commands exist (Debian also fires the
shared-mime-info/desktop-file-utils triggers on `/usr/share/mime/packages` and
`/usr/share/applications`, so declare `Depends`-free `triggers` is not needed;
explicit calls cover install.sh and minimal images). postrm `remove|purge`
runs the same to drop the type.
Integrator: none. Single PR title: "packaging: .sonora file association (MIME type, desktop MimeType/%f, launcher FILE argument, single-instance guard)"

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Second launch while running | Refuse politely, exit 0, notify; IPC "open in running UI" is a follow-up BACKLOG line |
| `sub-class-of text/plain` | Yes (session is JSON text; tools keep working) |
| Session folders (ADR-0018) as drop target | Accept a directory path in the launcher; MIME glob covers only the `.sonora` file |
| Several files selected | First wins, rest ignored with a stderr note |
| Per-user workaround on the owner machine | Left alone; remove at QA so the package is tested |
| `%f` vs `%F` | `%f` (one session) |
| Windows association | In this PR (owner); Inno [Registry] + sonora-open.ps1 |

## 13. Done =
- [ ] slice A merged (single PR, no contract PR)
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done (container; owner double-click)
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
