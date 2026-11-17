# ADR-0243: the Qt interface tests under MSVC (ADR-0008 P10 close-out)

Status: accepted (partial: three causes stay open, below)

## Context

Nightly run 43582648306, "Test the Qt interface (label ui)", passed 47 of 59
(ADR-0071 job). Twelve tests did not.

## Decision

Fix each at its cause, filter and skip none, and name the causes that are not
in the files this task owns.

| Test | Cause | State |
|---|---|---|
| ui_smart_controls, smart_controls, keymap, keymap_locale, keymap_coverage, keymap_console_contract, keymap_console_keys | "Not Run": the executables were never built. `sonora_portable_ui` depends only on the targets under `ui/qt` and `ui/edit_tools`; these tests are label `ui` but live in `ui/keymap` and `ui/smart_controls`. Not a PATH or DLL problem (they link no Qt, except `ui_smart_controls`, which `ui/qt/smart_controls` adds to `sonora_ui_session`'s directory and is collected with ui/qt). | Fixed: `ui/keymap/CMakeLists.txt` and `ui/smart_controls/CMakeLists.txt` add their test targets to `sonora_portable_ui` at the end of the top-level configure (`cmake_language(DEFER)`, the same hook `ui/smart_controls` already uses). `ui_smart_controls` was Not Run for the same reason: `test_ui_smart_controls` is created by a deferred include and so is not in the `ui/qt` collection at that point. Unverified until the nightly runs. |
| ui_keymaps | Test compared `std::filesystem` paths as strings: Qt gives `C:/x/xdg`, `operator/` joins with `\` on Windows. The code is right. | Fixed in `test_keymaps.cpp` (compare `generic_string`). |
| ui_edit (Save), ui_session_open, ui_session_templates | `platform::sync_data` in the neutral build (`common/platform/src/unsupported/file.cpp`) always returns false, so `SessionFolder::write_states` and every session write refuse ("writing ... failed"). Correct for a platform that cannot promise durability; the tests need a real one. | Open. Needs a Windows `platform::sync_data` (`FlushFileBuffers`) in `common/platform/src/windows` and the build selecting it: platform owner, not these test files. |
| ui_mix_layout | The Qt offscreen platform finds no fonts (`QFontDatabase: Cannot find font directory .../lib/fonts`), so text metrics differ and at 1280 px the note's width is negative (`note 16--278`). | Open. Needs fonts on the runner (workflow: `QT_QPA_FONTDIR`, or fonts copied into Qt's `lib/fonts`); `nightly.yml` belongs to ci_windows.r1114. |

## Rationale

A test that cannot pass because the platform lacks a capability stays red and
named; skipping it would hide that the Windows build cannot save a session.

## Consequences

Seven tests should turn green and one is fixed; four stay red until the two
open items land. This PR is partial for that reason.

## Alternatives

Skip or label the failing tests out (refused: gates rule). Make the neutral
`sync_data` return true (a lie about durability, refused).
