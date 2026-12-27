# Controls with no function, 2026-12-27

Owner's order: "a button with no function must go: understand what they did
before and why they still exist".

Sources: the plugin audit of the same day (`2026-12-27-audit-plugins.md`,
measured on the installed bundles), `git log -S` on each control, the code,
and a search of `ui/qt` for buttons that are permanently unavailable or have
no handler (hard-coded `*_available = false`, empty `onClicked`, commands of
the table that neither the engine nor the UI implements).

**Nothing here was built or run** (owner's order); the tests were edited by
reading. CI is the gate.

Rules applied:

- a control with no function leaves the editor or the window; its parameter
  id, its saved state and its automation stay, so an old session loads as it
  was (hidden, never deleted from the ABI);
- a control that works only in a context (engine, role, look-ahead) is drawn
  only in that context, no longer greyed. On a rack faceplate its slot stays
  its own, so the other controls do not move;
- a control that depends on the signal is not dead; it stays and is listed
  below with what moves it.

## Plugin controls

| Plugin | Control | What it did, since when | Why it does nothing | Done here |
|---|---|---|---|---|
| AS Finisher | `ceiling` (Ceiling, dB) | The sample-peak ceiling of the first Finisher (6935aba8a). | Superseded by `ceiling_dbtp` in #1243/#1246 (ADR-0356 decision 12); the id stayed because ids are append-only and an old state hands its value to `ceiling_dbtp`. Nothing reads it while running. | **Removed** from the panel and the list under it, now through `FaceRack::retired` (a table field, not a special case in `insert_model_faceplate.cpp`). Id and state untouched. |
| AS Finisher | `ceiling_dbtp` | True-peak ceiling (contract #1240, built #1243). | Not dead: the audit measured the package of 12-24 on a programme under the ceiling. It acts only on what reaches it. | Kept. Held by `suite.cpp` (guard_over_db). |
| AS Finisher | `open`, `dynamics` | Lift of a muffled top; ratio of the programme compressor. | Not dead: both have a 3 s memory and answer to a muffled or bursty source; the audit's 3 s of pink noise could move neither (#1399, `test_controls_answer.cpp`). | Kept. |
| AS Finisher | `loud`, `tilt`, `trim` | Modern engine's loudness, tilt and level (ADR-0356 sections 16, 17). | Classic ignores them. Were greyed on Classic. | **Drawn only on Modern.** |
| AS Finisher | `target` = File with no file | Steers to a learned file. | No file: falls back to the profile. | Kept (a state, not a control); unchanged. |
| AS Track Finisher | `body`, `bite`, `smash`, `space` | Modern's parallel-path macros (#1336), greyed on Classic since #1341. | A macro scales paths the role in use has: Body: Bass; Bite: Bass, Snare; Smash: Vocal lead, Vocal backs, Drum bus, Vocal bus; Space: Snare. On any other role, with no role, and on Classic, nothing. Guitar base has Body and Bite paths gated off (over the CPU class). | **Drawn only on Modern and on a role that has the path** (were greyed by #1399). |
| AS Track Finisher | `paths_on` | Switches the Modern paths. | Nothing on Classic or with no role. It is in the list under the panel, which has no conditions. | Not changed. Follow-up: the same condition for list rows. |
| AS Limiter | `true_peak` | True-peak detection (f28c6bece). | Needs the look-ahead's delay; at look-ahead under 0.5 ms (the default 0) the instant limiter runs and the switch moves nothing. | **Drawn only with the look-ahead at 0.5 ms or more** (was greyed by #1399). Note: `lookahead` itself applies at the next activation (audit row 1). |
| AS Tube | `sag` | Supply sag of the output stage (42b48020a). | The output stage is not run with IRON (`transformer`) at 0, the default. | **Drawn only with IRON above 0** (panel only). The audit also measured its effect at -98 dB with IRON on: that is DSP, left to the agent on the tube. |
| AS Tube | `noise`, `hum` | Modelled noise and mains hum (#141). | They work but at 100 % reach -117.5 and -130.7 dBFS: inaudible. | Not changed: the fix is a rescale in the DSP, which another agent owns today. If they stay inaudible they should leave the panel. |
| AS Amp | `input`, `mix`, `normalise` | Level into the capture, blend, level normalise. | No capture is installed, so the unit passes the input through. | Not changed (the amp/cab agent ships and loads a capture). |
| AS Cab | `trim`, `normalise` | IR trim and normalise. | No IR installed; both also apply only at activation. | Not changed (same agent). |
| AS Tone Match | `model_variant`, `cab_ir` | Choice of model variant and cab IR. | No model ships. | Not changed (same agent). |
| AS Tonal Trim | `match_average` | Averaging time of the Match analysis. | Not dead: steady noise has the same average at 30 s and 600 s. | Kept. |
| 18 plugins | 31 `reconfigures` parameters (audit row 1: quality, mode, look-ahead, bands, core, mains, range...) | Each works. | They are read at `prepare()` and the engine re-activates only on load or render (BACKLOG N1, open). | Not changed: one host and engine fix repairs all of them; removing them would remove working controls. |

## Buttons and menu entries in `ui/qt`

| Where | Control | What it was for, since when | Why it does nothing | Done here |
|---|---|---|---|---|
| Transport window | `◀◀` rewind, `▶▶` fast forward, `▶\|` go to end | Drawn with the window in #62, against commands of the table (`transport.rewind`, `transport.fast_forward`, `transport.go_to_end`). | No engine and no UI code implements the three commands (planned, BACKLOG Track 1); the keys only dimmed. | **Removed**: drawn only when the engine announces the command, so they return by themselves. |
| Tone Match window | `Record DI` | Meant to record the DI from the window (#1096). | `record_di_available` is always false and the button's handler was empty (`onClicked: {}`). | **Removed.** The DI is a take recorded with the transport, then "Choose DI file". |
| Tone Match window | `ML stem model` | Isolation by an ML stem model (#1096). | No build installs the model; `ml_installed` is always false. | **Removed**: drawn only where the model is installed. |
| Tone Match window | A/B `Reference` / `Mine`, and the tone tab's A/B sources | Listening to the chain against the reference. | No render path for the preview (`preview_available = false`; the tone tab's is set by its owner). | **Drawn only when A/B can run.** The line beside them still says why. |
| Mix Balance window | A/B `Without` / `With proposal` | Listening to the proposal. | No preview render (`preview_available = false`). | **Drawn only when A/B can run.** |
| Mix Balance window | `Loudest 60 s` | Analyse only the loudest minute. | Needs a loudness reading that is never given (`loudest_start_s = -1`). | **Removed**: drawn only where there is one. |
| Master Assistant | `Before` / `After` | Loudness-matched A/B of the chain. | The offline bounce runs no inserts, so there is no matched preview (`ab_preview = false`). | **Drawn only when a preview exists.** |
| Master Assistant | `Open Mix Balance` | Jump to the Mix Balance window. | `mix_balance_available = false`, from before the Mix Balance window existed. | **Kept and made to work**: the signal is wired (#1390) and the flag is now true, so it is drawn when the assistant sends a problem to the mix. |

## Found, not a button, left as is

- Key bindings with no implementation: `transport.play_half_speed`
  (Shift+Space), `transport.rewind`, `transport.fast_forward`,
  `transport.go_to_end` in `keymaps/protools.json`. A key press says so on
  the status line. Follow-up: implement in the engine or unbind.
- Commands of the table with no implementer and no control: `finisher.status`,
  `finisher.learn`, `mix.plan.ab` (contracts merged ahead of their code).
- Menus draw a command the engine does not announce as dimmed
  (`ShellModel::implemented`). Against today's engine no menu entry other
  than the transport keys above was found in that state; this was a text
  search of command ids against `engine/` and `ui/`, not a run.

## Not checked

- The editors on screen: no build, no screenshot.
- Controls of third-party plugins.
- The generic parameter list under a panel has no way to hide a row by
  context (`paths_on`); only retired ids are hidden there.
