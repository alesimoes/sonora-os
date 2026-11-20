# Plan: plugin-scan-stale-cache - a cache entry written for an unreadable probe answer, and the other unchecked reads

Status: approved   (owner's request, 2026-11-19; follow-up of #1032)
Written by: plugin-engineer   Dispatched by: lead   Architect sign-off: owner request 2026-11-19

## 1. Goal and user experience
The owner's `Sonora Tube Drive (mono)` stays refused ("its probe exited with
code 0 without an answer") because an engine without file descriptors cached a
read failure as a plug-in fault. #1032 stopped caching it; this removes what is
already on disk, gives the other reads of a child's output the same check, and
makes the panel's Retry work (it was greyed: `plugin.retry` is in the command
catalog and nothing in the engine handled it, so the hello never listed it).
Out of scope: the preset reader's reads, plan building, any wire change.
Acceptance: after the next start the plug-in is probed again and loads; Retry
is enabled on a refused chain and probes again; a crashed plug-in stays blocked.

## 2. Design  N/A - no screen change
## 3. Contracts and integrations
No contract, wire or protocol change: `plugin.retry` is already in the catalog
(ADR-0012 section 5.3). Cache version stays 2: a record is recognised by its
reason, exactly "its probe exited with code 0 without an answer". Only the old
read-failure path produced it: the host prints its record before exiting 0, a
real crash is a signal or another code, a bad answer names why in brackets.
Such a record drops its whole bundle from the loaded cache, so the next scan
enumerates and probes the bundle again; every other entry is kept. No ADR
(ADR-0012 already decides the command).
Reserved numbers: none.
## 4. DAW core  N/A
## 5. Plugins, DSP, host
Cache file: the scan's `cache_path` (`plugin-catalog.json` in the engine's
state dir, `engine/control/src/plugin_catalog_cache.cpp`).
New `plugin_scan_files.{h,cpp}`: `read_file_checked` (moved from the scanner),
`drop_unreadable_answers`, `forget_probe_record`. Scanner: `finish_bundles`,
`finish_list` and the `--version` read use the check, say why, cache nothing
(an unreadable bundle list no longer reads as "every bundle is gone");
`PluginScanner::forget`; `PluginHosting::retry`; `plugin.retry` handler in
`plugin_retry_command.cpp`.
## 6. UI  N/A - the QML already sends plugin.retry and greys it by `implemented`.
## 7. Tests
`engine/control/tests/test_plugin_scan_stale.cpp` (ctest `plugin_scanner_stale`,
label timing), the fake host learns `listunreadable`; the scanner tests' rig
moves to `plugin_scan_rig.h`; `test_plugin_catalog` checks `plugin.retry` is announced.
## 8. QA  N/A - needs the owner's session.
## 9. Quality checks
File size: scanner shrinks; new code in new files. RT audit N/A (control thread).
## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.
## 11. Dependencies and order
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| all | plugin-engineer | M | med | sonnet | fix/plugin-scan-stale-cache | origin/main | engine/control (scanner, hosting, tests) |

Single PR title: scan: a cache entry for an unreadable probe answer is probed again; plugin.retry works; unchecked reads checked
