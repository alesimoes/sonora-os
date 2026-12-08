# Plan: ui.phone.listen - Listen on the phone

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-08
Decision: `brain/decisions/ADR-0361-listen-on-phone.md`. Prototype (read for
look and behaviour, do not ship it): `/home/alexandre/sonora-celular.py`,
`/home/alexandre/sonora-celular.html`.

## 1. Goal and user experience  (architect)
1. Setup menu, "Listen on Phone...". The window opens with the switch off.
2. Switch on: URL, QR code, listener count, "use it on a network you trust".
3. Phone scans: the prototype's page. Headphone button plays the monitor
   output; counter, state, L/R meters; play/stop.
4. During a take (or record-ready) the phone's button is locked and the engine
   refuses it anyway.
5. Switch off or quit Sonora: the page goes dead; the old URL never works again.

Out of scope: Windows, internet access, HTTPS, other output pairs, any other
phone control, network or Wi-Fi setup in the image.
Acceptance: sections 7 and 8.

## 2. Design  (visual-designer)
N/A - the page keeps the prototype's CSS and layout; the window follows the
other Setup windows (movable, `ui/qt/qml/AboutWindow.qml` pattern). Page text
in pt (phone language `pt*`) or en.

## 3. Contracts and integrations  (architect + owner engineer)
- `transport.playback_start` / `transport.playback_stop` (ADR-0361 section 3)
  in `contracts/api/include/sonora/command.h`, `contracts/api/testing`
  FakeEngine, conformance, `docs/protocol/ssp/v1/` (schema and
  `coverage.json`), then `tools/contracts-lock.sh --update`.
- Reserved: ADR-0361. No protocol, state-layout or session-format change.
- No separate contract PR: the only consumer is this feature and the owner
  asked for one PR. Commit it first on the branch.

Helper command line: `sonora-phone [--control-socket PATH] [--port 8737]
[--bind ADDR] [--test-tone]` (`--bind` and `--test-tone` for tests; a loopback
bind accepts loopback peers only).
Stdout, one per line: `READY url=<url>`, `LISTENERS <n>`, `AUDIO ok|none`,
`ERROR <text>` then non-zero exit. Stdin EOF: exit.
HTTP, `<t>` the token: GET `/<t>` page; GET `/<t>/state` text
`<stopped|rolling|recording|ready|offline> <playhead> <rate>`; GET `/<t>/pcm`
s16le stereo, `X-Sample-Rate`; POST `/<t>/play`, `/<t>/stop` (header
`X-Sonora: 1`), reply as `/state`. `ready` locks the button like `recording`.
Acceptance: conformance and ssp schema tests green; contracts-lock clean.

## 4. DAW core  (rt-engineer)
No audio-thread change. Control thread only:
`engine/control/src/session_commands.cpp` and
`engine_control_server_dispatch.cpp` (held play: `playback_start` is held for
loading plug-ins and `playback_stop` releases it; neither is in
`starts_a_take`). One predicate "a take is running, pending or ready" used by
both commands; read how punch, quick punch and loop record wait before they
write it. `session_commands.cpp` and `engine_control_server_dispatch.cpp` are
long: if adding pushes either past 500 lines, put the two commands in a new
`playback_only_commands.cpp`.
Acceptance: engine tests of section 7.

`drivers/jack`: new target `sonora_jack_tap` (two input ports, connects
`sonora:out_1/2`, retries from a normal thread when they are absent or
reappear, `RingBuffer`, drop counter, rate). Callback: no allocation, lock,
log or syscall. No latency request.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - none.

## 6. UI  (ui-engineer)
- `phone/core`, `phone/app` (ADR-0361 sections 1, 2, 5); page in
  `phone/web/page.html`, embedded at configure time.
- `ui/qt/src/phone_share_model.{h,cpp}`: owns the helper behind an injected
  process interface (fake in tests), parses the lines, 2 s kill on switch-off,
  nothing persisted. Finds `sonora-phone` beside the running binary.
- `ui/qt/qml/PhoneListenWindow.qml`, a row in `SetupMenu.qml` (hidden when the
  helper is absent), QR from vendored `qrcodegen` (MIT) in
  `ui/qt/third_party/qrcodegen/`.
- Do not grow `Main.qml` beyond the one Loader and its wiring.
Acceptance: UI tests of section 7.

Wiring: root `CMakeLists.txt` (module, ctest label `phone`, Linux and JACK
only), `tools/module-deps.allow` (and `tools/check-deps.sh` if it lists module
roots), `install(TARGETS sonora-phone)`, `iso/staged.list` plus its
`tools/build-iso.sh` install line, `packaging/linux/copyright`,
`tools/test-deb-bundle.sh` expects the binary.

## 7. Tests  (tester)
No audio hardware, no wall-clock waits.
- Engine (`engine/control/tests`): each command in stopped, rolling,
  record-ready, record requested, recording, punch pre-roll, loop record,
  quick punch, plug-ins loading. A take state is never started, ended or
  disarmed.
- `phone_core`: token length and uniqueness; wrong token, wrong Host, foreign
  Origin, missing `X-Sonora`, GET on `/play`, oversize and truncated request,
  peer outside subnet; address choice from a fake interface list; slow
  listener drops while another is unaffected; 5th listener refused; the helper
  sends only the two playback commands (FakeEngine records them).
- `phone_e2e`: real `sonora-engine --backend fake`, `sonora-phone --bind
  127.0.0.1 --test-tone`; fetch page, state, play, stop, read PCM bytes;
  record, then assert play/stop leave it recording; close stdin, process exits
  and the port is free. Script style as `ui/client` tests.
- Tap: with `jackd -d dummy`, in `tools/test-engine-entrypoint.sh`: the helper
  reports `AUDIO ok` and non-silent PCM while the engine plays.
- UI: model with a fake process (off by default, ready, crash turns off,
  switch-off kills); headless QML for the menu row and window; QR matrix of a
  fixed string against a golden.
Acceptance: `tools/build-slot.sh tools/micro-build.sh` green; output in the PR.

## 8. QA  (tester)
Owner or hardware, listed unverified in the PR until run: scan with Android and
iPhone; hear it; delay slider; 20 on/off cycles during a take with zero xruns;
SIGSTOP the helper during a take; install the `.deb` and boot the image on a
wired network; a ufw-enabled machine with the documented rule.

## 9. Quality checks
RTSan on the tap callback if `tools/rtsan-jack.sh` can host it, else say so;
ASan on `phone_core`; code review focus on the HTTP parser, peer policy and
the take predicate; `rt-safety-auditor` on the tap. Docs:
`docs/user/listen-on-phone.md` (use, security note, `ufw allow from
<subnet> to any port 8737 proto tcp`, firewalld rich rule, Wi-Fi client
isolation), `docs/user/README.md`.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`.

## 11. Dependencies and order
One implementer, one branch, one PR. Commit after each stage; at most three
build cycles.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| The whole feature, stages A-E | rt-engineer | L | high | opus | feat/phone-listening | origin/main + this plan | below |

Stages: A the two commands and engine tests (section 3, 4). B `phone/core`,
page, tests. C `phone/app`, JACK tap, e2e. D interface, QR, UI tests. E
packaging, image, docs, `tools/pre-pr.sh`.
Integrator: N/A - one author. Review and test by other agents.
Single PR title: `phone: listen to the monitor output on a phone (ADR-0361)`.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| New token each switch-on, or a bookmarkable one? | New each time |
| Page language | pt for `pt*`, else en |
| Engine not on JACK/PipeWire | Helper runs, says no audio |
| Image without a network address | Window says so; network setup is a separate item |
| Open PRs also editing the catalogue or ssp coverage (#1276) | Rebase on it if it lands first |

## 13. Done =
- [ ] stages A-E on `feat/phone-listening`
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA of section 8 done or listed unverified
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no new file past ~500 lines (vendored QR excepted)
