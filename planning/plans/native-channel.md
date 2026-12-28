# Plan: native.channel - AS Channel

Status: approved by the coordinator's task (owner approved the design,
`planning/plans/native-console-channel.md`). Decisions: ADR-0406.

## Slice
One slice, dsp-engineer; difficulty L, risk med (one plugin).

1. `plugins/native/channel`: processor, table, response, suites, presets.
2. Lists: CPU class, descriptions, groups, editor tests.
3. Faceplate `FaceplateChannel.qml` on the shared console parts of
   `feat/as-console-eq`; help page; UI test.

## Verify
`tools/micro-build.sh` (dsp_channel, dsp-measure channel, native_*, ui_*),
then a bench on the reference machine before the bundles lose EXPERIMENTAL.

## Not in this slice
Golden files; CPU figure. (The mixer compact view and slot dots followed on
the same branch, ADR-0406 section 7.)
