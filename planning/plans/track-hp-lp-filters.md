# Plan: track-hp-lp-filters - Built-in high-pass and low-pass on every track

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-12

Owner request (2026-12-12): "em cada track coloca um low pass e um hi pass".

Existing state checked on origin/main (2026-12-12): no built-in track filter.
HPF/low-cut appears only in the mix assistant (`engine/control/src/mix_space*.cpp`,
`ref_style.cpp`) which *inserts an EQ plugin* with a low band; native EQ plugins
(ADR-0011/0012) carry HP/LP bands but cost an insert slot and are not per-strip
controls. This plan adds the strip filters; it does not change the plugins or
the mix assistant (follow-up line: assistant may later set the strip HPF
instead of inserting an EQ).

## 1. Goal and user experience  (architect)
- Every audio track (mono, stereo, widened mono per ADR-0367) has an HPF and an
  LPF in its channel strip, mixer and edit-window strip, above the inserts.
- Each filter: In/Out button, frequency knob (HPF 20 Hz-2 kHz, default 80 Hz;
  LPF 1 kHz-20 kHz, default 12 kHz; log taper; Alt/Option-click resets), slope
  selector 12 / 24 dB/oct (default 12). Both default OUT.
- Off = bit-exact bypass. Change of frequency/slope/in-out is click-free.
- Saved in the session, undoable (one undo step per gesture), automatable is
  OUT of scope for v1 (follow-up), and included identically in live playback,
  render-in-place, bounce and offline mix.
- Out of scope: buses, aux, master, MIDI/instrument tracks' pre-synth path
  (instrument tracks get it on their audio output like audio tracks), resonance
  control, other slopes.
Acceptance: QA scenarios of section 8 pass; session reopens with values.

## 2. Design  (visual-designer)
Compact strip row "HPF / LPF" between input section and inserts: two mini
knobs with a lit In button each and a 12/24 toggle; value tooltip in Hz.
Own names only (design-faceplates rule). Mixer narrow mode: two buttons only,
right-click opens a small popover with the knobs.
Deliverables: spec note in `docs/design/track-filters.md`. No committed screenshots.
Acceptance: ui-engineer builds from it without a question.

## 3. Contracts and integrations  (architect + rt-engineer)
- New header `contracts/api/include/sonora/api/track_filters.h`:
  `struct TrackFilter { bool enabled; float freq_hz; uint8_t slope_db; }`,
  `struct TrackFilters { TrackFilter hp, lp; }`, ranges/defaults as constants,
  `clamp_track_filters()`.
- Messages: `SetTrackFilters{track_id, TrackFilters}` command and
  `TrackFilters` in the track state snapshot; `EngineControl::set_track_filters`.
- Fake engine (`contracts/api/testing/src/fake_engine.cpp`) stores and echoes it.
- Session file: `filters` object per track; absent = defaults (off), so older
  sessions load unchanged.
- ADR-0371 "Built-in track high-pass and low-pass filters".
Reserved numbers: ADR-0371; protocol 122 -> 123; session format 33 -> 35
(34 is taken by open PR "colour plugins open at 4x"; if that PR is abandoned,
still use 35, gaps are allowed). Coordinator confirms at launch.
Acceptance: contract test `test_track_filters_wire.cpp` (round-trip, clamping,
`kProtocolVersion == 123`); model test reads a format-33 file with filters off.
Per owner rule this contract may be its own small first PR; default: it is,
merged before slices 4-6 rebase on it.

## 4. DAW core  (rt-engineer)
- Position: after input trim/polarity, before the first insert, pre-fader.
  Why: Pro Tools and Logic channel-strip practice puts cleanup filters before
  dynamics, so a compressor is not driven by rumble; it also keeps the filter
  out of the widening insert's width change (ADR-0367): it runs at the
  track's source width (1 ch for mono, 2 for stereo), and widened mono is
  filtered while still mono, cheaper and identical in result.
- DSP: minimum-phase biquads (RBJ Butterworth, Q=0.7071 for 12 dB; two cascaded
  Butterworth sections Q 0.5412/1.3066 for 24 dB). Zero latency, nothing to report
  to PDC. Implemented in `common/dsp` as `TrackFilterBank` (neutral module, no
  platform header, ADR-0008 §1).
- Click-free: target params pushed through the existing lock-free parameter
  path; coefficients interpolated per block toward target (one-pole smoothing of
  freq in log domain, recompute coefficients per 32-sample sub-block). In/out
  toggle crossfades 10 ms between filtered and dry, then stops processing (off
  = bit-exact: branch skipped, state reset when fully out).
- RT: state preallocated at track creation for 2 channels; no alloc/lock/throw/log;
  denormal flush already active on the audio thread.
- Offline render, RIP and bounce use the same per-track chain function, so
  live and bounce agree by construction (one code path; test asserts it).
Paths: `common/dsp/{include/sonora/dsp,src}/track_filter_bank.*`,
`engine/core/src/track_chain*.cpp` (hook), model + session_file I/O in
`common/model` (new file `track_filters_io.cpp`, not grown into `model.h`).
Acceptance: section 7 engine tests pass; RTSan clean on the track chain.

## 5. Plugins, DSP, host  (dsp-engineer)
`TrackFilterBank` DSP and its frequency-response tests are written by
dsp-engineer; CPU: 4 biquads/channel worst case, negligible. Test targets named
`dsp_track_filter*`, reachable from `sonora_portable`, `SONORA_DSP_QUICK=1`, < 5 s.
Acceptance: `ctest -R dsp_track_filter` green.

## 6. UI  (ui-engineer)
Strip row in mixer and edit-window strips (Qt/QML strip component), bound to
`set_track_filters` and the track snapshot; undo via the existing command/undo
service (one step per drag gesture). Keymap: no default key; two commands
`track.hpf.toggle`, `track.lpf.toggle` registered for selected tracks, unbound
in `keymaps/protools.json` and `logic.json` (user can bind).
Acceptance: UI test drives knob + toggle against the fake engine and sees the
command; narrow-mode popover test.

## 7. Tests  (tester)
- Contract: wire round-trip, clamp, defaults, protocol 123.
- Model: save/load, format-33 file loads with filters off, undo.
- DSP: -3 dB at cutoff (+/-0.5 dB) for both slopes, slope at 1 decade (12/24 dB
  +/-1.5), DC/Nyquist behaviour, stability over range, off = bit-exact.
- Engine: sweep freq during playback, max sample-to-sample step bounded (no
  click); toggle crossfade; mono, stereo and widened-mono tracks.
- Live vs bounce: same session rendered realtime-path and offline, null to
  -120 dBFS.
- UI: section 6.
Labels: module labels per ADR-0007 §7; no `timing` label needed (no wall clock).
Paste `tools/local-ci.sh --dry-run` in the PR.

## 8. QA  (tester)
Pink noise on mono, stereo and widened tracks: engage HPF 200 Hz/24, sweep,
toggle, LPF 2 kHz/12; listen and meter for clicks; save, reopen; bounce and
RIP, compare to live capture; old session opens with filters off.

## 9. Quality checks
RTSan on track chain and TrackFilterBank; rt-safety-auditor on slice 4;
ASan/TSan nightly. Files < 500 lines (new files, not growth of track chain).
Code-review focus: smoothing correctness, bit-exact off, session back-compat.
Docs: user page `docs/user/track-filters.md`, ADR-0371, `brain/INDEX.md` line.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`;
CLAUDE.md RT rules; ADR-0008 §1 portability for `common/dsp`.

## 11. Dependencies and order
contract PR (slice A) -> B, C, D, E in parallel -> integrator -> one PR.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A contract + ADR-0371 + fake + session I/O | rt-engineer | M | high | opus | feat/track-filters-contract | origin/main | contracts/api, fake_engine, common/model, brain |
| B TrackFilterBank DSP + dsp tests | dsp-engineer | M | med | sonnet | feat/track-filters-dsp | A | common/dsp |
| C engine hook, smoothing, RIP/bounce path | rt-engineer | M | high | opus | feat/track-filters-engine | A (+B header) | engine/core |
| D strip UI, commands, keymaps | ui-engineer | M | med | sonnet | feat/track-filters-ui | A | ui/qt, keymaps |
| E docs + QA + live-vs-bounce test | tester | S | low | haiku (test) / sonnet (QA) | feat/track-filters-tests | A | engine/core/tests, docs |
Integrator: rt-engineer of slice C.
Single PR title: "Track HPF/LPF on every channel strip, off by default (ADR-0371, protocol 123, format 35)"
Delivery grouping: A is the small contract PR; B+C+D+E land together as the one feature PR.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Position before or after inserts? | Before inserts, pre-fader (section 4) |
| Slopes offered | 12 and 24 dB/oct only |
| Automation | Not in v1; BACKLOG follow-up |
| Buses/master | Not in v1 |
| Widened mono: filter before or after widening | Before (source width) |
| Format 34 collision | Use 35 |
| Mix assistant using strip HPF | Follow-up, not this PR |
| Resonance/Q | Fixed Butterworth |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
