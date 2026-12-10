# Plan: mixassist.automated_tracks - Gain staging skips tracks whose fader is not heard

Grade: M, risk med (control planner and one UI report helper; no RT path, no
contract). Tier: senior (as assigned).

## 1. Goal and user experience
The Mix Assistant's Gain step proposed `SetMix` fader moves on tracks whose
volume is played by a lane (any automation mode but Off): Apply "worked" and
nothing was heard. Such a track is now skipped with a visible note ("volume
automated: not adjusted; adjust the automation or set the track to Off"),
and the Applied report says "not adjusted" for a fader move on one, never
"fader -3 dB".

## 2. Design
N/A: text only, in the existing note and report rows.

## 3. Contracts and integrations
No contract change. The model has no static trim that sums over the volume
lane: VolumeTrim is an automation lane, and the trim fader (`Track::trim()`)
is live engine state, not stored in TrackMix. Nothing to write instead, so
the plan's existing `notes` carry the skip.

## 4. DAW core
`common/model/include/sonora/model/fader_heard.h`: `fader_heard(track, mix)`
(Off, or no Volume lane) and `muted_as_heard(track, mix)` (with a Mute lane
in a reading mode the track counts as muted only when every point mutes).
The engine is the reference (session.cpp automation_targets/lane_param): in
every mode but Off a Volume lane replaces the static fader, Trim included
(the volume lane plays as Read and the fader there is the trim fader).
`GainStagingPlanner::propose` uses both.

## 5. Plugins, DSP, host
N/A.

## 6. UI
`ui/qt/mix_assistant/applied_report.cpp`: a SetMix gain change on a track
whose fader is not heard is reported as not adjusted.

## 7. Tests
`engine/control/tests/test_mix_planner_automated.cpp`: Read + volume lane
gives no SetMix and a note; Off and Trim without a lane still apply; a mute
lane overrides the static mute. `ui/qt/tests/test_applied_report.cpp`: the
line for an automated track.

## 8. QA
Synthetic sessions only.

## 9-10. Quality and standards
Files under 500 lines; no new globals.

## 11. Dependencies and order
None.

## 12. Risks and open questions
The request said "Off/Trim": the engine plays the volume lane in Trim, so
Trim with a volume lane is skipped too (default taken: follow the engine).

## 13. Done =
The tests above pass; the Gain step never proposes an inaudible fader move.
