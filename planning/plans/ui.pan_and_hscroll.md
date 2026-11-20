# Plan: ui.pan_and_hscroll - Middle-button pan in Mix and Edit; Edit horizontal scroll bar

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20
Context: owner request 2026-11-20 (and clarification: with the middle button
held, dragging pans HORIZONTALLY, primary; vertical is optional).

## 1. Goal and user experience  (architect)
1. Mix window: hold the middle button anywhere over the strips area (on a
   strip body, a gap, the sections) and drag left/right: the strips move with
   the pointer (grab-and-drag: content follows the hand). Master, groups
   list and the bar stay fixed. Vertical movement while dragging also
   scrolls when the window is shorter than a strip (what Mix does today;
   kept).
2. Edit window: hold the middle button over the timeline (clips, empty
   lanes, take lanes) or over the track-header column and drag left/right:
   the timeline pans in time. The ruler rows pan with it (they read the same
   view). Vertical: default is HORIZONTAL ONLY in the Edit timeline; the
   wheel still scrolls vertically (open question 1).
3. Edit window gets a horizontal scroll bar under the track area: thumb
   position = view start, thumb length = visible span / total span;
   dragging the thumb scrolls, a click on the track beside the thumb pages
   one view, and it follows zoom (zoom in: thumb shrinks). It sits under the
   timeline only; the track-header column stays fixed and is not under it.
   It looks and acts like the Mix `StripScrollBar` (hit zone 6/8 px, thumb
   at least 24 px).
Out of scope: vertical scroll bar in Edit (headers and lanes already scroll
by wheel; separate item if wanted), keymap changes, scrub/zoom tools.
Acceptance: section 7 tests pass; the owner can middle-drag in both windows.

## Findings: why it does not work today  (architect, from the code)
Mix (`ui/qt/qml/MixWindow.qml` ~425, `StripScrollBar.qml`):
- The handler exists and a test passes (`test_mix_scroll.cpp` ~213: middle
  press and drag on a gap moves `contentX` to 100..160 px). So the plain
  case works in the test; the cause is NOT "button not accepted": no
  `MouseArea` over it takes `Qt.MiddleButton` (only the notification toasts
  and `AutomationModeButton` use `AllButtons`; `ScrollFrame` is a
  non-interactive Flickable with a wheel handler; `StripScrollBar`'s
  MouseArea is left-only and is outside the strips).
- Probable cause (ASSUMPTION, unmeasured): the `DragHandler` is declared
  inside the `Flickable`, so QML puts it on the Flickable's `contentItem`,
  which moves with `contentX`. `translation` is measured in that moving
  parent's coordinates, and the code also subtracts `strips.contentX`, so
  every scroll step changes the next translation: in a real, continuous
  drag the view jitters or runs away (the test drives only two big jumps,
  which hides it).
- Second suspect: over strip controls (sliders, text fields, insert slots)
  a child that accepts the press can keep it from the handler;
  `overControl()` only guards the wheel.
Measurement that settles it (hand to researcher/tester): a QTest with 20+
small `mouseMove` steps with the middle button over a strip body (not a
gap), logging `contentX` per step; and a run on the owner's Qt build logging
`translation`.
Edit (`EditWindow.qml` ~540, `session_model_gestures.cpp` `wheel`,
`EditController::scroll_by`, `ViewState` in `edit_controller.h`):
- The timeline is not a Flickable. Horizontal position is `ViewState.scroll`
  (frame at the left edge), zoom is `ViewState.fpp` (frames per pixel),
  `x_of(f) = (f - scroll) / fpp`. It moves sideways only by wheel with
  Shift (or horizontal wheel/touchpad), zoom-to-fit, follow and keyboard.
  There is no bar: nothing in `EditWindow.qml` or `SessionModel` exposes a
  view start, span or content length (only `scrollY`), so a bar cannot be
  bound yet. That is why the owner sees none.
- The timeline `MouseArea` is `acceptedButtons: Qt.LeftButton`, so the middle
  button is unused there. grep MiddleButton in `ui/qt`: only the Mix
  DragHandler and its test; no key in `keymaps/*.json`. No collision; the
  Zoomer/Scrubber tools use the left button.

## 2. Design  (visual-designer)
N/A - reuses the Mix scroll bar's look (`StripScrollBar.qml`, Theme
tokens); no new faceplate. Cursor `Qt.ClosedHandCursor` during a middle drag.

## 3. Contracts and integrations  (architect + owner engineer)
`SessionModel` (`ui/qt/src/session_model.h`; implementations in a new
`session_model_hscroll.cpp`), bound to `EditController::view()` and
notified by the existing `viewChanged`:
- `Q_PROPERTY(qreal viewStartFrames)`, `viewSpanFrames` (= width * fpp),
  `viewContentFrames` = `max(session_end * 1.05, viewStart + viewSpan)`
  (the 5 % tail `zoom_fit_session` uses; never smaller than what is shown,
  so recording past the end keeps a sane thumb).
- `Q_INVOKABLE void scrollToFrame(qreal frame)` (clamps at 0, no upper clamp,
  as the wheel has none) and `Q_INVOKABLE void panBy(qreal dxPx, qreal dyPx)`
  (wraps `EditController::scroll_by`, then `sync()`).
Fake/test: `SessionModel` over the existing test Rig in `ui/qt/tests`; no
engine contract, no wire, no protocol change.
ADR: ADR-0300 "Edit view scroll model: bar bound to frames, middle-button
pan" (the bar is in frames so it follows zoom; the pan is a view gesture on
the session model, not a Flickable). Travels with the code, not a separate
PR. Reserved: ADR-0300 (0298 meter, 0299 group override); protocol N/A.
Acceptance: `viewContentFrames >= viewStart + viewSpan` always;
`scrollToFrame(-5)` leaves `viewStartFrames == 0`.

## 4. DAW core  (rt-engineer)
N/A - UI only; nothing on the audio thread.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - none.

## 6. UI  (ui-engineer)
Slice A (Mix): move the middle `DragHandler` out of the Flickable's content
into a sibling `Item` over `strips` (same anchors, higher `z`, not
scrolled); take the delta from `centroid.scenePosition -
centroid.scenePressPosition` (immune to the moving content) and apply
`scrollBy(start - delta)`; `grabPermissions:
PointerHandler.CanTakeOverFromAnything` so a control under the pointer cannot
keep the middle button; closed-hand cursor while active. Wheel and
`overControl()` unchanged. Keep vertical.
Slice B (Edit bar): new `EditHScrollBar.qml` (EditWindow.qml is 604 lines:
it only gains an instance, ~8 lines). Anchored under `timeline`
(`x: Theme.trackHeaderWidth`, same width), 14 px incl. hit zone; the track
area's bottom margin grows by its height while visible, above
`samplePanel`. Bound to `viewStartFrames`, `viewSpanFrames`,
`viewContentFrames`; thumb drag -> `scrollToFrame`; click beside the thumb
pages by `viewSpanFrames`; hidden when content <= span. A separate item
copying `StripScrollBar`'s thumb maths (no refactor in this PR: refactor and
feature never share a PR).
Slice C (Edit pan): a `DragHandler` (`acceptedButtons: Qt.MiddleButton`,
`target: null`, scene-position delta as in A) on a sibling Item over the
`tracks` Item (header column and timeline), calling `session.panBy(-dx, 0)`
with the incremental delta; horizontal only. The timeline `MouseArea` stays
left-only. The header column stays fixed sideways by construction (its x
never reads the scroll).
Files: `ui/qt/qml/MixWindow.qml`, `ui/qt/qml/EditWindow.qml`,
`ui/qt/qml/EditHScrollBar.qml`, `ui/qt/src/session_model.h`,
`ui/qt/src/session_model_hscroll.cpp`, `ui/qt/CMakeLists.txt`.
Acceptance: section 7.

## 7. Tests  (tester)
- New `ui/qt/tests/test_mix_pan.cpp` (label `ui`; test_mix_scroll.cpp stays
  as is): middle press ON A STRIP BODY (free area, and over a slider) and
  drag with 20 small `QTest::mouseMove` steps: `contentX` ends at start -
  total delta (+-1 px, no overshoot), monotonic at every step. Regression
  for the jitter. Drag is simulated as in test_mix_scroll.cpp:
  `QTest::mousePress/mouseMove/mouseRelease(&view, Qt::MiddleButton, ...)`
  on the QQuickView.
- New `ui/qt/tests/test_edit_hscroll.cpp` (label `ui`): (1) `editHScrollBar`
  is visible when content > span and the thumb is span/content of the track;
  (2) Ctrl+wheel zoom in: thumb narrows; (3) left-drag the thumb 100 px:
  `viewStartFrames` = 100/room * (content - span); (4) click beyond the
  thumb pages by one span; (5) middle drag 150 px left on the timeline:
  `viewStartFrames` grows by 150 * fpp, `scrollY` and header x unchanged;
  (6) a left press on the timeline still reaches `session.press`.
- `ui/qt/tests/test_edit_navigation.cpp`: `scrollToFrame(-5)` -> 0; `panBy`.
- Waits on `contentX`/`viewStartFrames` change, progress-bounded.
- Local-ci context: ui only. `tools/micro-build.sh` for the diff (UI micro
  builds may need `tools/build-slot.sh --detach` + `tools/build-wait.sh`).
Acceptance: all pass; command and output in the PR.

## 8. QA  (tester)
Mix with 12+ strips: middle-drag over a fader, an insert slot, a meter and
a gap; the wheel over a control still changes the control; left drag on a
fader unchanged. Edit: Ctrl+wheel zoom, thumb shrinks and follows; drag
thumb to the end; middle-drag over a clip neither moves nor selects it;
Smart/Zoomer/Scrubber left gestures unchanged; track headers stay put
sideways. Screenshots are not committed.

## 9. Quality checks
No RT path; no sanitizer beyond the normal micro build. EditWindow.qml (604)
grows by the ~8-line instance only (extract if more); MixWindow.qml change
is in place. Review focus: handler parent (not the Flickable content),
scene coordinates, no new globals. Docs: ADR-0300; add "middle-drag = pan"
to any shortcut doc that lists the wheel gestures.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
Merge order (shared files): the group-override PR
(`ui.group_override_modifier`, in progress, edits MixWindow.qml and
EditWindow.qml) lands FIRST; this feature starts from main after it and
rebases. If dispatched earlier, slices branch from origin/main and rebase
onto it before the single PR is opened. The regions differ (group modifier:
header and strip controls; here: the strips Flickable handler at ~425, and a
new bar/handler at the end of the `tracks` Item), so conflicts should be
textual only. Meter notation (ADR-0298) touches ChannelStrip, not these.
One feature, one PR (owner 2026-11-04). No separate contract PR: the
contract is 5 SessionModel members, its ADR and a Rig-backed test, inside
the same PR, as the first commit.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| 0 Contract: SessionModel members + ADR-0300 + test | ui-engineer | S | med | sonnet | feat/pan-hscroll-contract | main after group-override | session_model.h, session_model_hscroll.cpp, ADR |
| A Mix middle-drag fix + test | ui-engineer | S | med | sonnet | feat/pan-hscroll-mix | main | MixWindow.qml, test_mix_pan.cpp |
| B Edit scroll bar | ui-engineer | M | med | sonnet | feat/pan-hscroll-bar | slice 0 | EditHScrollBar.qml, EditWindow.qml, test_edit_hscroll.cpp |
| C Edit middle-drag pan | ui-engineer | S | med | sonnet | feat/pan-hscroll-pan | slice 0 | EditWindow.qml, test |
All at most med: one screen each, no RT, no engine, no wire. B and C both
edit EditWindow.qml: the same agent does B then C.
Integrator: lead names one ui-engineer (sonnet).
Single PR title: ui: middle-button pan in Mix and Edit; Edit gets a horizontal scroll bar

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| 1. Vertical scroll while middle-dragging in Edit? | No: horizontal only in the timeline (owner clarification); the wheel keeps vertical. Mix keeps vertical (needed when the window is shorter than a strip). |
| 2. Mix root cause is an unverified assumption | Slice A first writes the 20-step test (middle drag on a strip body); whatever it shows is reported; the parent/scene-coordinate move is made anyway; QA over controls decides the second suspect. |
| 3. Upper limit of the Edit bar | content = max(session end * 1.05, shown end); no hard right clamp, as the wheel has none. |
| 4. Middle click without drag | Nothing; no paste-on-middle-click. |
| 5. Bar placement vs the sample panel | Above `samplePanel`, inside the `tracks` Item; panel unchanged. |
| 6. Touchpad two-finger horizontal scroll | Already works through `wheel`; unchanged. |

## 13. Done =
- [ ] contract slice merged into the feature branch
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
