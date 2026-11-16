# Plan: video.timecode - Timecode formats and frame rates, session start

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-15
Grouped items: ships in ONE PR with video.track (one context: video,
driver-engineer); this plan is the first group, video.track follows in the
same feature branch. Optional post-launch work (ADR-0025), never blocks a
release. Verified 2026-11-15: no commit on origin/main implements the item;
only `Timecode{origin,fps}` and a six-value `Fps` exist in the model.

## 1. Goal and user experience  (architect)
Session setup offers 23.976, 24, 25, 29.97 non-drop, 29.97 drop, 30, 30 drop,
48, 50, 59.94 (ND and DF) and 60. The user picks a rate and a session start
(default 01:00:00:00); ruler, counters and clock show timecode in that rate,
drop-frame skipping frame numbers 00 and 01 each minute except every tenth.
Changing rate keeps the start's absolute position, not its digits. Out of
scope: the video file (video.track), LTC/MTC (drivers.sync.*), pull-up/down
audio resampling.
Acceptance: `ctest -R timecode` passes, including drop-frame round trips over 24 h.

## 2. Design  (visual-designer)
N/A - reuses the Session setup dialog; one rate picker and one start field.

## 3. Contracts and integrations  (architect + owner engineer)
ADR-0255 (rates, drop-frame maths, start semantics). Append to `Fps` in
`model.h`: F30df, F48, F50, F59_94, F59_94df, F60 (append only; stored values
of the existing six must not change). New header
`common/model/include/sonora/model/timecode.h`: pure `frames_to_tc` /
`tc_to_frames`, integer maths only, no allocation, any thread. New operation
`SetTimecode{origin,fps}` in its own header `op_timecode.h` (undoable,
replicated). Session file stores fps by name; an unknown name is a load error
(fail loudly). Fake: none needed (pure functions); contract test is a golden
table of drop-frame boundaries.
Reserved numbers: ADR 0255, protocol 84, session-file format bump if the codec
requires it.
Acceptance: golden test passes; old sessions load unchanged.

## 4. DAW core  (rt-engineer)
N/A - the transport counts samples; timecode is derived for display on the
control thread. The audio thread is untouched.

## 5. Plugins, DSP, host
N/A - no processor.

## 6. UI  (ui-engineer)
Rate picker and start field in Session setup; clock and ruler formatting call
`timecode.h`. Regenerate and open docs/images scenes touched (setup, Edit
window ruler).
Acceptance: choosing 29.97df updates the ruler; screenshots committed.

## 7. Tests  (tester)
`common/model/tests/test_timecode.cpp` (label model): drop-frame boundaries,
every rate round trip, rate change keeps position; op codec round trip and
undo; session-file load/save of every rate. UI: formatter unit test.

## 8. QA  (tester)
Set 29.97df, start 01:00:00;00, play across minutes 1 and 10: counter skips
;00 and ;01 except on the tenth. Save, reopen, undo and redo the rate change.

## 9. Quality checks
No RT path touched. Review focus: enum append order, integer-only maths (no
float drift at 59.94). Docs: brain spec note.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`. New operations go in a new header, not at the end of
`operations.h`; the `Operation` variant grows by this one alternative only.

## 11. Dependencies and order
Contract slice A -> B and C in parallel -> integrator -> one PR with video.track.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A contract: Fps, timecode.h, SetTimecode op, ADR, golden test | driver-engineer | M | high | opus | plan-vt-a | main | common/model |
| B setup UI and ruler formatting | ui-engineer | M | med | sonnet | plan-vt-b | A | ui |
| C tests and session-file back-compat | tester | S | low | haiku | plan-vt-c | A | common/model/tests |
Integrator: the lead names one (driver-engineer).
Single PR title: video: timecode rates and session start, video track locked to the timeline

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| 30 drop-frame and 48/50 rates needed? | include 30df; 48/50/60 non-drop; 59.94 gets DF |
| Rate change while a video is loaded | refuse with a message until the video is re-imported |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
