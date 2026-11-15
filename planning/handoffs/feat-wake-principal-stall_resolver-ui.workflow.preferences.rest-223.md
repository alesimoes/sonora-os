# Handoff: ui.workflow.preferences.rest stall resolver (r570)

Branch `feat/wake-principal-stall_resolver-ui.workflow.preferences.rest-223`,
worktree `.claude/worktrees/stall-prefs-rest-223` (sibling of the daemon checkout).

- Merged sub-branches contract + engine (origin) and ui (local 162eda70) on
  origin/main; CONTRACTS.lock regenerated (`tools/contracts-lock.sh --update`).
- Closed the UI path without session_model.h (held by eng-53): SocketEngine
  send_settings + settings/telemetry handed to poll(); ControlAdapter
  send_settings + SettingsSink; EngineSettingsControls is a QObject bound in
  main.cpp as `engineSettings`; five rows in PreferencesWindow.qml.
- Tests: ui/qt/tests/test_preferences_engine_settings.cpp (controls + adapter),
  ui/client/tests/test_socket_engine.cpp `engine_settings_cross_the_socket`.

Verify: `tools/build-wait.sh 20261114-234940-1412645` (narrowed micro build,
`--files-from .micro-files-prefs223.txt`); pre-pr passes with
PRE_PR_ALLOW_PROTOCOL=1 (protocol 71 reserved in the plan).
Next: build green -> push, open PR `ui.workflow.preferences.rest: ...`.
