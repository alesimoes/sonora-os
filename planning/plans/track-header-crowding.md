# Plan: track-header-crowding - Edit window track header: controls on top of each other

Status: approved
Written by: coordinator (small UI bug from the owner's screenshot, 2026-12-13)
Dispatched by: coordinator

## 1. Goal and user experience
Owner: "aqui está encavalado os botões". Edit window, header heights of about
64 px (roomy, not large), a track in two groups: the name row (group chips,
playlist ▾, automation ▸), the I/O row with the height button ↕, and the
R I S M / automation / gain row touch or overlap, and the last row sits on the
separator. Expected: at every track height, no two visible items of the header
overlap, rows have at least 1 px between them and nothing covers the bottom
separator. Out of scope: new controls, header width, Mix window.
Acceptance: the geometry test of section 7.

## 2. Design
No new assets. Keep the look (`.claude/rules/design-faceplates.md` UI
direction). Where the height cannot hold everything, shrink controls or drop a
duplicate (the ↕ button duplicates the drag edge and its right-click menu)
rather than stack it.

## 3. Contracts and integrations
N/A - QML layout only.

## 4. DAW core
N/A

## 5. Plugins, DSP, host
N/A

## 6. UI (ui-engineer)
Paths: `ui/qt/qml/TrackHeader.qml`, `ui/qt/qml/GroupTags.qml` if needed.
TrackHeader.qml is near the 500-line guideline: split if the change passes it.
Measure the real geometry at every named height and a few custom ones before
changing it; do not rely on the arithmetic in the comments.

## 7. Tests
`ui/qt/tests/test_edit_header.cpp` (or a new file for this area): for each
track height (mini, small, medium, large, jumbo and the edges 46, 59, 60, 95,
96, 170), with a track in two or more groups, with takes and automation, the
rectangles of the visible header controls do not intersect each other and stay
above the separator. The test fails before the fix.

## 8. QA
Screenshot of the header at the owner's height before and after (not committed).

## 9. Quality checks
`tools/micro-build.sh --image ui` through the build lock; code-reviewer.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.

## 11. Dependencies and order
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| layout | ui-engineer | S | low-med | sonnet | fix/track-header-crowding | origin/main | above |
Single PR title: ui: track header controls no longer overlap at any height

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Group chips with the same 3 letters ("Bat Bat") | keep; the hint names each group |

## 13. Done =
- [ ] geometry test passes, failed before
- [ ] micro-build command and output in the PR
- [ ] code review done, one PR, base main

## 14. Added 2026-12-13: Mix does not respect hide (same PR)
Owner: switching from Edit to Mix, Mix shows everything open and ignores the
hide toggle. Reproduce first (do not assume which toggle): tracks hidden by the
group eye, the track list and Hide Members; aux/VCA strips hidden in Mix after
Edit <-> Mix; the Groups list closed by the user (MixWindow sets
`open: width >= 1600` and writes it back to `session.groupsListOpen`); inserts,
sends and other sections the user hid. Expected: what the user hid stays hidden
across the window switch. Each reproduced path gets a failing test first.
PR title: ui: track headers no longer overlap; Mix keeps what was hidden
