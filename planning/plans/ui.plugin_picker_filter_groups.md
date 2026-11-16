# Plan: ui.plugin_picker_filter_groups - insert picker fits the slot and groups by category

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-15

## 1. Goal and user experience  (architect)
Today the insert chooser lists every plugin in the catalog
(`InsertController::browse`) and a width mismatch is only refused after the
click (`InsertController::refusal`). New:
- The list shows only plugins that fit the slot's track. A mono track lists
  mono plugins, a stereo track stereo ones; for the native bundles that is
  `sonora-X-mono` on a mono track and `sonora-X` on a stereo one, never both.
  Mono->stereo plugins: see section 12 (default: only if the engine accepts them).
- Plugins are grouped under fixed headings in this order: Dynamics, EQ,
  Distortion/Saturation, Reverb, Delay, Modulation, Utility/Analysis,
  Instruments, Other. The group comes from the plugin's declared class.
- A footer toggle "Show all formats" lists the hidden plugins greyed, with the
  existing refusal text, so a user is never left wondering where one went.
  Search and favourites keep working inside the filtered list.
Out of scope: Plugin Manager grouping (PluginManagerModel keeps its own
category filter), user tagging, the send/bus chooser.
Acceptance: see 6 and 7.

## 2. Design  (visual-designer)
N/A - group headings and a footer toggle in the existing PluginBrowser.qml
list style; no new faceplate.

## 3. Contracts and integrations  (architect + owner engineer)
No contract change. Checked on main: `api::PluginInfo` (contracts/api
messages.h) already carries `categories` (LV2 class labels, or VST3
subCategories split at '|'), `inputs` and `outputs`; the probe record v3
carries categories (plugins/host lv2_host.cpp:242, vst3_host.cpp:956).
The native bundles already declare a class: every
`sonora_native_plugin(... LV2_CATEGORY "lv2:...Plugin" VST3_CATEGORIES ...)`
in plugins/native/*/CMakeLists.txt sets one (classes in use: Compressor,
Dynamics, EQ, Distortion, Gate, Limiter, Delay, Reverb, Chorus, Phaser,
Modulator, Pitch, Simulator, Spatial, Utility) and it reaches the bundle via
plugins/native/format/src/dpf/DistrhoPluginInfo.h.in. No TTL change is
needed; a test guards that no native bundle lands in Other (a future plugin
shipped without a class fails it).
Decision, the mapping, in a new pure unit `ui/qt/src/plugin_groups.{h,cpp}`
(case-insensitive label -> group; the first label of the plugin's list that
matches wins):
- Dynamics: Dynamics, Compressor, Limiter, Gate, Expander
- EQ: EQ, Equaliser, Filter
- Distortion/Saturation: Distortion, Waveshaper, Simulator, Saturator
- Reverb: Reverb
- Delay: Delay, Echo
- Modulation: Modulator, Chorus, Flanger, Phaser, Tremolo, Pitch, Spatial
- Utility/Analysis: Utility, Analyzer, Analysis, Meter, Mastering
- Instruments: Instrument, Synth, Generator
- anything else, or no category: Other. VST3 "Fx" is ignored (as
  `shown_categories` does).
ADR: ADR-0249 "insert picker: slot-format filter and category groups" (the
table, the rule that a pure function of PluginInfo and track channels decides,
the "Show all formats" escape). It travels with the code.
Reserved numbers: ADR 249, protocol none (80 not needed, released), formats none.
Acceptance: `git diff origin/main -- contracts plugins` shows tests at most.

## 4. DAW core
N/A - the engine keeps refusing a wrong-width AddInsert.

## 5. Plugins, DSP, host
N/A - classes are already declared. Unverified: third-party classes outside
the table land in Other, which is acceptable.

## 6. UI  (ui-engineer)
1. `plugin_groups.{h,cpp}`: `group_of(const api::PluginInfo&)` and
   `fits(const api::PluginInfo&, uint32_t channels)`. `fits` is the width
   test now inside `InsertController::refusal`, moved so there is one rule.
2. `InsertController::browse(category, search)` gains the track and a
   `showAll` flag, returns rows in group order, name-sorted inside a group;
   `categories()` returns the groups present.
3. PluginBrowser.qml: group headings, the "Show all formats" toggle, greyed
   rows with the refusal reason, groups in the sidebar. Keep objectNames.
4. The list refreshes when the browser opens for another track
   (`browserTrack` already drives it).
Files: ui/qt/src/plugin_groups.h/.cpp (new), insert_controller.cpp/.h,
ui/qt/qml/PluginBrowser.qml, ui/qt/CMakeLists.txt,
brain/decisions/ADR-0249-*.md, brain/INDEX.md line, plugin browser
screenshot under docs/images (regenerate, open, list in the PR).
Acceptance: micro build of the ui targets via `tools/build-slot.sh`;
test_inserts green; screenshot regenerated.

## 7. Tests  (tester)
- New ui/qt/tests/test_plugin_groups.cpp (label ui): each class and VST3
  subcategory, Fx ignored, unknown -> Other.
- test_inserts.cpp: a mono track lists only mono-width plugins and a stereo
  one only stereo; showAll lists the rest with the existing refusal text;
  group and sort order.
- A test over the native class list: none lands in Other.
- `tools/local-ci.sh --dry-run`: ui context only.
Acceptance: `ctest -L ui` for the touched targets is green.

## 8. QA  (tester)
Mono track, slot A: only mono plugins, grouped. Stereo track: stereo ones.
Search "comp" finds the compressor under Dynamics. "Show all formats" reveals
greyed entries and clicking one shows the refusal. A VST3 with "Fx|Reverb"
lands under Reverb; a plugin with no category sits in Other.

## 9. Quality checks
No RT code. insert_controller.cpp must stay near 500 lines: if it passes, the
chooser part moves to `insert_chooser.cpp` as a pure move in its own commit
before the behaviour change. Review focus: one width predicate; no allocation
per frame in QML bindings. Docs: ADR-0249 and its INDEX line.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
No contract PR. One feature, one PR; lands after ui.track_input_selector.
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A. plugin_groups unit, InsertController browse and fits, tests | ui-engineer | M | med | sonnet (pleno) | feat/ui-picker-groups | origin/main | plugin_groups.*, insert_controller.*, tests |
| B. PluginBrowser.qml headings and toggle, ADR-0249, screenshot | ui-engineer | M | low | sonnet (pleno) | feat/ui-picker-qml | slice A | PluginBrowser.qml, ADR, INDEX, docs/images |

Integrator: the same ui-engineer lands B on A (sequential, one branch).
Single PR title: ui.plugin_picker_filter_groups: insert picker shows plugins that fit the slot, grouped by category

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Does the engine accept a mono->stereo insert on a mono track? `refusal()` today requires inputs == outputs == channels, so it refuses one. | List exactly what `refusal()` accepts (same width). Mono->stereo shows only under "Show all formats", greyed. Researcher: measure whether the insert chain can widen a track mid-chain; if yes, that is a separate contracts-first item, not this PR. |
| A plugin declares several classes (Compressor and Dynamics)? | The first matching label in its list wins; both map to Dynamics. |
| Third-party classes outside the table? | Other. |
| Do VST3 plugins declare width by subcategory? | Not used; width comes from the probed inputs and outputs. |
| Where do favourites go? | The existing Favourites row stays on top, ungrouped. |

## 13. Done =
- [ ] contract PR merged (N/A, none)
- [ ] slices merged into the feature branch
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
