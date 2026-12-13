# Plan: multi-clip-selection - Shift/Ctrl-click picks several clips, and edits act on all

Status: approved
Written by: coordinator (owner, 2026-12-13)   Dispatched by: coordinator

## 1. Goal and user experience
Owner: "como eu seleciono mais de um pedaço de uma pista? deveria ser com shift
ou control, não?" Today only the Grabber's Object sub-mode (ADR-0376) picks
several clips, and the picks only drag along their tracks.
Expected, with the Grabber (Time and Object) and the Smart tool's lower half:
- Shift-click or Ctrl-click adds or removes a clip, on the same or any track.
- A plain click picks one and drops the others.
- Dragging a picked clip moves them all, in time and across tracks (same track
  offset for all; refuse with a notice if any has no valid target).
- Delete, Cut, Copy, Paste, Duplicate act on all picks, keeping their relative
  positions and tracks. Each edit is one undo step.
Out of scope: rubber-band box, multi-clip colour/rename (ADR-0150).

## 2. Design
Picks are drawn as Object mode draws them today. No new assets.

## 3. Contracts and integrations
No protocol or format change: compose existing operations in one Compound
(ADR-0375, ADR-0376). If one is truly needed, stop and report. Record the
behaviour as an update to ADR-0376.

## 4. DAW core / 5. Plugins
N/A - interface only.

## 6. UI (ui-engineer)
`ui/qt/src/edit_tool_modes.cpp`, `edit_controller*`, clipboard and delete
paths, `ui/edit` as needed; `docs/user/`. First check what Shift and Ctrl
already mean for a press or drag with these tools and keep those gestures;
report any conflict and the default taken. Files near 500 lines are split.

## 7. Tests
Controller tests per behaviour above (same track, two tracks, undo), existing
range-selection and Object tests still pass.

## 8. QA
The flows of section 1 by test; hand QA is the owner's.

## 9. Quality checks
`tools/micro-build.sh --image ui` through the build lock; code-reviewer.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.

## 11. Dependencies and order
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| all | ui-engineer | L | med | sonnet | feat/multi-clip-selection | origin/main | above |
Single PR title: ui: Shift/Ctrl-click picks several clips; move, delete and copy act on all

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Ctrl-drag already has a meaning | keep it; only the click without drag toggles |
| Grouped or looped clips | picked whole, as Object mode does |

## 13. Done =
- [ ] tests of section 7 pass (command and output in the PR)
- [ ] `tools/pre-pr.sh` clean; one PR, base main
