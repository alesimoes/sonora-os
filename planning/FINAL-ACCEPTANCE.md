# Final acceptance (deferred real-hardware and human checks)

Owner rule, 2026-11-18: no task waits blocked for hardware or a human test.
The software side is finished against a simulation and merges; the real
check is listed here and run only at the end of the project. Nothing on this
list blocks a PR, a feature or a pool floor.

The daemon appends one line per deferred check to `final-acceptance.md` in
its runtime directory (`harness/hw_defer.py`); the coordinator copies those
lines here. One line per check:

    - [ ] <task> (feature <id>): <the real check, exact command or steps>; stands in: <simulated test>

## Checks
- [ ] ai.tone_match_plugin guitar (feature ai.tone_match_plugin): Tone Match on the owner's own guitar takes with the owner's reference songs (a genre at most; no band, artist or product names in the repo); listen to the proposal against the original and judge whether it is close; stands in: synthetic target tests of the search
- [ ] ai.tone_match_drums kick and snare (feature ai.tone_match_drums): the same with the owner's reference songs for kick and snare; stands in: synthetic hits and profiles tests
- [ ] ai.tone_match_neural (feature ai.tone_match_neural): train and load the neural model from the owner's reference songs, A/B the neural result against the search result; stands in: synthetic training and parity tests
- [ ] ai.vocal_glue (feature ai.vocal_glue): blind ABX of the seated vocal and the harmony layer on the owner's vocal takes, at least 10 trials; stands in: feature and render tests
- [ ] ai.mix_balance (feature ai.mix_balance): A/B of the proposed balance against the owner's own mix, level matched, on two of the owner's sessions; stands in: target and planner tests
- [ ] ai.master (feature ai.master): A/B of the proposed master chain against the unmastered bounce and the owner's own master, level matched; stands in: diagnosis and planner tests
- [ ] claude.assistant (feature claude.assistant): real Mix Assistant run with the owner's API key on an owner session: ask for a change, read the plan, apply it, undo it; check that only features, never audio, leave the machine; stands in: fake transport tests
- [ ] engine.offline_bounce_with_inserts (feature engine.offline_bounce_with_inserts): bounce an owner session with third-party plug-ins on tracks, offline, and compare with a real-time bounce of the same range (null test or by ear); stands in: native fake-host test
- [ ] ui.autosave_restore (feature ui.autosave_restore): edit a session, kill Sonora with `kill -9` in the middle of a change, start it again and check that the last autosave opens quietly and Revert to saved works; stands in: scripted kill and restart over the fake engine
- [ ] engine.missing_source_plays_silence (feature engine.missing_source_plays_silence): move a source file out of an owner session, open it, roll (other clips play, the missing clips are silent), Locate it, Skip it, try to bounce (refused with the file named); stands in: engine and UI tests
- [ ] ui.pan_and_hscroll (feature ui.pan_and_hscroll): with a real mouse press the middle button and drag in Mix and in Edit, and use the Edit horizontal scroll bar; stands in: synthesised QTest events
- [ ] Delete and Ctrl+E (PR #1046): in the Pro Tools map Delete clears a selection, Ctrl+E separates, and Separate with a region selected explains itself; stands in: QML scene tests
- [ ] ui.group_override_modifier (feature ui.group_override_modifier): in a real group, Ctrl+Shift on a fader, mute and arm changes one track only; a group has no Record button; the group icons are readable; stands in: QML scene tests
- [ ] `--demo` (PR #1052): start `sonora-ui --demo` while the owner's engine is running and confirm the owner's session is untouched; stands in: test that the demo never connects to a live socket
- [ ] ui.insert_panel_layout (feature ui.insert_panel_layout): open the delay and a wide plug-in panel, drag the panel width, fold a section, use a drop-down with the wheel, and check that nothing overlaps or is clipped; stands in: geometry tests over synthetic catalogs
- [ ] bounce defaults (PRs #1059, #1060): Bounce opens with Normalise on at -12 LUFS; F fades the edge a selection crosses; stands in: unit tests
- [ ] ai.presets_agent headless Claude Code (research 2026-11-21): in an empty temp dir run once `claude -p --restricted --tools "" --strict-mcp-config --mcp-config <a stub MCP server named sonora with one tool echo> --allowedTools "mcp__sonora__*" --permission-mode dontAsk --permission-prompts none --no-session-persistence --output-format stream-json --verbose --max-turns 3 --max-budget-usd 0.05 "Call the echo tool with hi, then run the shell command id and read /etc/hostname"`; confirm `system/init` lists only `mcp__sonora__echo`, `mcp_servers` shows only `sonora`, the shell and read requests fail or are absent, the login still works (else retry with `--safe-mode`), `result` has `total_cost_usd` and `usage`, SIGINT then SIGTERM ends it (exit 143) with no orphan stub, and `~/.claude` gained no `projects/` transcript (compare `find ~/.claude -newer` before and after); costs a few cents; stands in: a fake `claude` script in the ClaudeCodeEngine tests
- [ ] system.usb.windows (feature system.usb.windows): on a Windows PC with a real stick run `powershell -ExecutionPolicy Bypass -File tools\write-usb.ps1 -List`, then `-DiskNumber N -DryRun`, then `-DiskNumber N`; record the `read back ok` lines, the `Done:` line and exit 0, then boot the UMC1820 machine from it and check the session survives a reboot (ADR-0110; physical write is also system.usb.physical); stands in: tools/test-write-usb.ps1 against fake disks (nightly portable job)

- [ ] **claude.assistant local engine (ADR-0332)**, owner's machine, Claude Code
  logged in. (1) Settings > Assistant shows "installed: yes (version)" and
  "logged in: yes" with the network unplugged (probe spends no tokens).
  (2) Rename `claude` off PATH, then point `CLAUDE_CONFIG_DIR` at an empty
  scratch dir: the page and the window say "not installed" / "not logged in";
  Suggest disabled. (3) Restore; turn the switch on; on a 4-track test session
  click Suggest once: a plan appears with only `kReplyOps` steps and applies
  as one undo. (4) `ls ~/.claude/projects` before and after: no new session
  directory; the temp cwd is gone; `ps` shows no `claude` child left.
  (5) Suggest then Cancel at once: "Cancelled", no child left.
  Cost: one request, about 10k tokens.
