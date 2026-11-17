# Display run: plug-in editor windows

Checklist for ADR-0286. It runs the editor path of ADR-0088 under a real
display with a real VST3 plug-in. No code changes are made by this run; a
failure is reported as a bug against ADR-0088.

## Before you start

- A display: WSLg, or labwc on the appliance. Note the stack and its version.
- A VST3 plug-in you own or may use, with its own editor (not a generic one).
  Note its name and vendor in the results, not in the repository.
- An engine build and the plugin host built with X11 (`sonora-plugin-host`).
  A build without X11 answers every OpenEditor with "no X11" and is not a run.
- Isolate the runtime: `export XDG_RUNTIME_DIR=$(mktemp -d)`. Do not run
  against the owner's live engine or its database.
- Keep a terminal log of the engine and the host (the host's stderr).
- Start a timer source you trust for the reply times (the log timestamps are
  enough; say which you used).

## Scenarios

Run each in order on a fresh session. Mark each row in the results table.

### 1. Open

1. Load the VST3 plug-in on an insert of a track.
2. Use the insert's edit action in the UI (ADR-0088: the UI asks the engine,
   the engine asks the host; the UI never talks to the host).
3. Record: the time from the request to the window appearing, and the
   `EditorOpened` reply time from the log (must be under the 5000 ms
   `kReplyTimeoutMs`).
4. Record: where the window was placed (corner, centre, or compositor choice)
   and whether it is a separate toplevel with no parent.
5. Pass: one window, showing the plug-in's own editor, no blank window.

### 2. Double open (raise)

1. With the editor from scenario 1 open, use the edit action again on the same
   insert.
2. Pass: no second window; the existing window is raised to the front. The UI
   shows the refusal as a held notice, not a 2.5 s status line (ADR-0088).
3. Record: whether the window was raised over other windows; whether focus
   moved to it.

### 3. Close

1. Close the editor with the window's close control.
2. Pass: the window closes; the log shows `EditorClosed` once; the insert
   shows `Closed` and the edit action opens it again.
3. Record: whether focus returned to the UI after close (the main window takes
   the keyboard again without a click).
4. Record: any parameter value changed in the editor is kept on the insert
   after close (ADR-0088: values reach the document through ParamTouched).

### 4. Host crash while open

1. Open the editor (scenario 1).
2. Kill the plug-in host process from another terminal:
   `pkill -9 sonora-plugin-host` (with the isolated runtime).
3. Pass: the engine stays up and keeps recording; the editor window goes away
   with the host; the insert shows `Failed` or `Closed` with the host's reason,
   and the UI offers the generic editor, never a blank window.
4. Record: the state and reason shown; whether the engine stayed up; whether
   any take was lost (must be none).

### 5. No DISPLAY (Failed with reason)

1. Start the engine and host with `DISPLAY` unset: `env -u DISPLAY ...`.
2. Use the edit action on a VST3 insert.
3. Pass: `Failed`, with the reason "no display to open a plugin editor on
   (DISPLAY is not set)"; the UI shows that reason and offers the generic
   editor.
4. Record: the exact reason text shown, and the `EditorFailed` reply time.

### 6. LV2 refused

1. Load an LV2 plug-in that has a UI, on an insert.
2. Use the edit action.
3. Pass: `Failed` with the host's reason that LV2 UIs are not hosted yet; the
   UI offers the generic editor; nothing opens.
4. Record: the exact reason text shown, and the `EditorFailed` reply time.

## What to record for every scenario

- `OpenEditor` reply time in milliseconds (from the log), or "n/a" where no
  OpenEditor was sent.
- Placement of the window (scenario 1 and 2).
- Focus back to the UI after close (scenario 3), and whether raise moved focus
  (scenario 2).
- The exact reason text on `Failed` (scenarios 4, 5, 6).
- Anything unexpected: a second window, a blank window, a hang, a lost take.

## Results

Fill in the date, display stack and plug-in for the whole run. Use
`pass`, `fail` or `not run` (with the reason) in the status column.

| # | Scenario | Status | Reply time (ms) | Placement | Focus back to UI | Reason text shown | Notes |
|---|---|---|---|---|---|---|---|
| 1 | Open | | | | n/a | n/a | |
| 2 | Double open (raise) | | n/a | | n/a | n/a | |
| 3 | Close | | n/a | n/a | | n/a | |
| 4 | Host crash while open | | n/a | n/a | n/a | | |
| 5 | No DISPLAY (Failed with reason) | | | n/a | n/a | | |
| 6 | LV2 refused | | | n/a | n/a | | |

Run record:

- Date:
- Display stack and version:
- Engine and host build (commit):
- VST3 plug-in (name only):
- Operator:

## When the run is done

A run with every row `pass` (or `fail` with a bug filed against ADR-0088)
closes the display part of the editor item. Commit the filled table with the
run record; do not change the scenarios in the same commit.
