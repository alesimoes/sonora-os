# Plan: ui.usability_pass_1 - usability pass 1 (Edit header, Mix strip, toolbar, dialogs)

Status: approved   (approved only by architect sign-off, below)
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-16
Source: `brain/research/2026-11-16-daw-usability-review.md` on
`origin/research/daw-usability-review` (PR #888). Finding numbers below are
the owner's list (I/O first); the review's own numbers are in brackets as [R n].

## 1. Goal and user experience  (architect)
The engineer reads every screen without guessing: track names are whole,
mono/stereo and track kind are visible, the Mix strip has labelled sections,
Bus/Aux/Send/Main look different from each other, the toolbar has text where
icons are ambiguous and cannot overlap, and the dialogs say where things go.
Owner rules apply: Pro Tools workflow, Logic-level polish, compact layout,
numbers-only I/O (`In 1`, `Out 1-2`); Output, Bus, Aux, Send and Main stay
distinct. QML and Qt-side view models only.

In scope (findings):
- #4 [R4] truncated track names; #5 [R5] M/S and kind badges.
- #6 [R6] Mix strip sections; #7 [R7] without its I/O part: Bus/Aux strip look
  and grouping [R16], chooser headings, send popup kept inside the window,
  "FMP" spelled out.
- #8 [R8] toolbar; #10 [R12] Bounce; New Tracks [R10]; insert states [R13];
  Preferences [R14]; permanent banner and key-hint strip [R15]; Edit header
  views [R9].

Out of scope: #1 In/Out chips, #2 master Out, #3 output menu, the I/O part of
#7 and #9 I/O Setup tabs (all PR #887, `feat/hw-outputs`); engine, model or
wire changes; the review's "smaller points" (own follow-up lines).

Acceptance: each slice's acceptance in section 6 plus the screenshots in 8.

## 2. Design  (visual-designer)
The review's "Fix" lines are the spec; section 6 says which line each slice
takes. Shared tokens (slice K): `kind.audio/aux/bus/master/midi` colours and a
16 px badge size in `theme.h`; one `KindBadge.qml` (`M`/`S` width, kind icon),
reused by Edit and Mix. Section headers 9 px caps `text.dim`, 1 px dividers.
Chips and popups elide in the middle with a tooltip.
Deliverables: `docs/images/` scenes of every touched screen, regenerated (the
review's captures were never committed). Own names only, no brands.
Acceptance: the author opens each regenerated image and lists it in the PR.

## 3. Contracts and integrations  (architect + owner engineer)
N/A - no contract change. Every item reads data the UI already has (track
width and kind, sends, inserts, bounce options). If a slice finds it needs a
new field (for example a track's stereo width is not in the view model), it
stops and messages the architect; that becomes its own small contract PR first.
ADR: none new (QML polish decides no architecture); one amendment line in
ADR-0250 only if slice T1 changes its toolbar layout rules.
Reserved numbers: none (no ADR, protocol or format).

## 4. DAW core  (rt-engineer)
N/A - nothing runs on the audio thread; no engine or model file is touched.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no plugin or host change (insert states are drawn from the insert
status the UI already receives).

## 6. UI  (ui-engineer)
Four feature groups, one PR each (owner 2026-11-04: group by context). Inside
a group the slices share a branch and run in the listed order.

Group E, Edit header (`feat/ui-edit-header`):
- E1 two-row header: full-width name row (double click to edit), controls row;
  the name never gets under 10 characters; chips elide in the middle (the chip
  component is #887's, E1 only gives it a row and width); Small height keeps
  one row. Kind/width badge left of the name, stereo waveform in two lanes from
  Medium height, meters follow width [R4, R5].
- E2 header views I/O / Inserts / Sends / Fader from the track-list menu at
  Large height, reusing the Mix `Views` chips [R9]. After E1 (same files).

Group M, Mix strip (`feat/ui-mix-strip`):
- M1 sections Inputs / Inserts / Sends / Output with 9 px headers and
  dividers; send slot = name + thin level bar; empty slots blank (letter on
  hover); pre/post marker under the inserts; insert dot (green active, amber
  bypass, grey inactive, dim name when bypassed) [R6, R13 slot part].
- M2 Bus and Aux strips: header band + kind badge, grouped to the right with a
  divider, 72 px narrow option; chooser headings Buses / Aux Inputs; popup
  flips to stay inside the window; `FMP` shown as "Follow main pan" [R7, R16].
  After M1 and #887 (shares `ChannelStrip.qml` and the output chip).

Group T, toolbar and status (`feat/ui-toolbar-polish`), after #880 merges:
- T1 Edit modes as text buttons, clusters with 12 px gaps, fixed 150 px counter
  showing the whole position, right cluster with reserved width so Nudge and
  Take 1 cannot overlap, a tooltip with the key on every icon [R8].
- T2 one 22 px status line: warnings as a counted badge, key hints on demand
  (the `Keys:` text at `Main.qml:505` and `TransportBar.qml:384`) [R15].

Group D, dialogs (`feat/ui-dialogs`), starts now:
- D1 Bounce: destination row (folder, `Import into session`), tooltip on
  disabled bit depths, one `Bounce` button whose label follows Render, title
  shows the range [R12].
- D2 New Tracks: `Track name` placeholder, toggle `Assign inputs
  automatically`, Aux rows show Output (default `Main`), tooltips on greyed
  fields, Enter creates, Esc cancels, 28 px targets [R10]. First extract the
  panel from `Main.qml` into `NewTracksPanel.qml` (Main.qml is 2805 lines).
- D3 Preferences tabs Audio / Session / Display / Editing; device, buffer and
  rate first; the engine-owned case says what to do [R14].
- D4 Insert panel: `Remove` in the danger token away from `Editor`, the three
  `no data` meters folded to one line [R13 panel part].

Acceptance (all groups): the review's Fix line of each finding holds on the
regenerated scene; no text clipped at 1440x900; popups stay inside the window.

## 7. Tests  (tester)
View-model and layout tests, no wall-clock waits: extend `test_mix_layout.cpp`
(section order, empty slot, pre/post marker, bus grouping, popup flip),
`test_bounce_window.cpp` (destination, label follows Render),
`test_preferences*.cpp` (tab order, engine-owned message),
`test_compact_toolbar.cpp` from #880 (no overlap at the narrowest width,
counter width), a new `test_edit_header.cpp` (name row never under 10
characters, kind/width badge, views at Large), and a New Tracks test (Enter,
Esc, Aux Output default). Label: the existing `ui` ctest label. Run
`ctest -L ui` through `tools/build-slot.sh`; the PR gate is `tools/micro-build.sh`.
Acceptance: commands and output in each PR; screenshots listed.

## 8. QA  (tester)
Scenes (regenerate, open): edit, edit-new-tracks, mix, mix-sends,
mix-views-expanded, bounce, preferences, transport-modes, plugin panel. Check a
24-character track name, a stereo track, an Aux and a Bus strip, a send popup
at the right edge, a narrow window, a disabled bit depth. Unverified: real DPI
and kiosk font metrics, hover tooltips; QA reports them as such.

## 9. Quality checks
No RT path touched (RTSan and auditor N/A). Four files are over ~500 lines:
`EditWindow.qml` (844), `ChannelStrip.qml` (759), `MixWindow.qml` (751),
`Main.qml` (2805). So E1 extracts `TrackHeader.qml`, M1 extracts
`StripSections.qml`, D2 extracts `NewTracksPanel.qml`, each as its own commit
before the feature commit (refactor and feature never share a commit).
Reviewer focus: tokens not literals, no brand names, no duplicate chip
component. Docs: one line per new component in `.claude/context/ui.md`.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
Order against the open PRs (both touch `EditWindow.qml` and `Main.qml`):
1. #880 (`ui.compact_toolbar`) merges first; then group T.
2. #887 (`feat/hw-outputs`: In/Out chip, `TrackOutputButton.qml`, master Out,
   output menu, I/O Setup) merges before E1 and M2, which place its chips.
3. Slice K and group D do not wait: they touch `BounceWindow.qml`,
   `PreferencesWindow.qml`, `InsertPanel.qml` and new files; only D2's
   `Main.qml` extraction rebases onto #880/#887 (mechanical).
Landing order: K and D (parallel to #880/#887), then E, M and T as their
prerequisite lands. The groups touch disjoint files, so E, M and T then run in
parallel.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| K shared badge + tokens | ui-engineer | S | low | haiku | feat/ui-kind-badge | main | `ui/qt/qml/KindBadge.qml`, `ui/qt/src/theme.h`, `theme_object.h`, `ui/qt/CMakeLists.txt` |
| D1 Bounce | ui-engineer | M | low | sonnet | feat/ui-dialogs-d1 | main | `qml/BounceWindow.qml`, `src/bounce_request.h`, `tests/test_bounce_window.cpp`, `src/scenes/bounce*.cpp` |
| D2 New Tracks | ui-engineer | M | low | sonnet | feat/ui-dialogs-d2 | main, rebase on #880/#887 | `qml/NewTracksPanel.qml` (new), `qml/Main.qml`, `src/new_tracks_spec.*`, `src/scenes/edit_new_tracks_dialog.cpp` |
| D3 Preferences | ui-engineer | M | low | sonnet | feat/ui-dialogs-d3 | main | `qml/PreferencesWindow.qml`, `src/preferences.*`, `tests/test_preferences*.cpp` |
| D4 Insert panel | ui-engineer | S | low | haiku | feat/ui-dialogs-d4 | main | `qml/InsertPanel.qml` |
| E1 Edit header | ui-engineer | M | med | sonnet | feat/ui-edit-header-e1 | #887 + K | `qml/TrackHeader.qml` (new), `qml/EditWindow.qml`, `tests/test_edit_header.cpp`, `src/scenes/edit_tracks.cpp` |
| E2 header views | ui-engineer | L | med | sonnet | feat/ui-edit-header-e2 | E1 | `qml/TrackHeader.qml`, `qml/TrackListWindow.qml`, `qml/EditWindow.qml` |
| M1 strip sections | ui-engineer | M | med | sonnet | feat/ui-mix-strip-m1 | K | `qml/ChannelStrip.qml`, `qml/StripSections.qml` (new), `qml/InsertSlot.qml`, `qml/SendSlot.qml`, `tests/test_mix_layout.cpp` |
| M2 Bus/Aux, chooser | ui-engineer | M | med | sonnet | feat/ui-mix-strip-m2 | M1 + #887 | `qml/AuxStrip.qml`, `qml/SendChooser.qml`, `qml/SendWindow.qml`, `qml/MixWindow.qml` |
| T1 toolbar | ui-engineer | M | med | sonnet | feat/ui-toolbar-polish-t1 | #880 | `qml/CompactToolbar.qml`, `qml/NudgeButton.qml`, `qml/CounterField.qml`, `qml/ToolIconButton.qml`, `tests/test_compact_toolbar.cpp` |
| T2 status line | ui-engineer | S | med | sonnet | feat/ui-toolbar-polish-t2 | T1 | `qml/EditorStatusBanner.qml`, `qml/Main.qml` (status area), `qml/TransportBar.qml` |

Reviews: code-reviewer pleno per PR; tester pleno. No slice is XL.
Integrator: the lead names one per group (D, E, M, T); each group is one PR.
K folds into whichever group lands first.
Single PR titles: `ui.usability: Edit track header, badges, views`;
`ui.usability: Mix strip sections and Bus/Aux strips`;
`ui.usability: toolbar and status line`;
`ui.usability: Bounce, New Tracks, Preferences, insert panel`.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Is a track's stereo width in the view model? | Assume yes (New Tracks creates stereo); if not, message the architect, a small contract PR first |
| Does the header views / height choice persist? | No; if a window-format key is wanted it is its own PR |
| Does the real UI reserve the banner and key strip, or is that demo-only? | Check on the real engine first; T2 only restyles what exists |
| Stereo two-lane waveform cost at 48 tracks | Medium height and above only; researcher to measure frame time on `edit_48_tracks` (unverified) |
| Does "Import into session" have an engine call? | Use the existing import path; if absent, the checkbox lands greyed with a reason and a BACKLOG line |

## 13. Done =
- [ ] contract PR merged (N/A)
- [ ] every slice merged into its group branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
