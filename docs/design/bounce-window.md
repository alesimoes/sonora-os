# Bounce window - visual spec (ui.bounce_range, ui.bounce_result, offline inserts, master loudness rule)

One spec for the whole Bounce Mix window, because four plans now edit the same
dialog. It joins what is on main with what is approved and not yet built, and
says which is which.

| Part | Source | State |
|---|---|---|
| RANGE: Whole, Selection, Loop, Custom, tail, warm-up, file length | `planning/plans/ui.bounce_range.md`, ADR-0302, `ui/qt/qml/BounceRangeBlock.qml` | on main |
| LOUDNESS: Normalise on at -9 LUFS | `ui/qt/qml/BounceWindow.qml` (`normalise: true`, `targetLufs: -9`) | on main |
| LOUDNESS owned by the master chain (Normalise off, disabled, Override) | `planning/plans/ai.master.md` (ADR-0318 section 8), `docs/design/master-assistant-window.md` section 5.9 (PR #1118) | pending (ai.master) |
| MODE: Offline or Real time, the reason when Offline is off | `planning/plans/engine.offline_bounce_with_inserts.md` section 1 and 4, ADR-0305, `contracts/api/include/sonora/api/bounce_offline.h` | built (ui.offline_bounce_inserts S4): states A to F, `bounceOfflineReason`; the line "Offline skips the active inserts" is gone |
| MODE: measured speed | `brain/research/2026-11-20-offline-bounce-speed.md` (R0) | built: `bounceSpeed` from 10 % on, measured from the click; no figure is promised before it is measured |
| RESULT: saved path, Open folder, Open file, Copy, duration, LUFS | `planning/plans/ui.bounce_result.md` section 1 A, ADR-0306 | pending; duration and LUFS are not on the wire yet (section 10, Q2) |
| RESULT: dropouts, positions, `FinishedWithDropouts`, `stop_on_dropout` | `planning/plans/ui.bounce_result.md` section 1 B, ADR-0306, `contracts/api/include/sonora/api/bounce_report.h` (PR #1131) | pending: the contract is in PR #1131, not on main |
| Missing audio refusal and "Locate missing audio..." | ADR-0301, `ui/qt/qml/MissingMediaDialog.qml`, `bounceLocateMissing` in `BounceWindow.qml` | refusal and button on main; the engine text is ADR-0301's |

Rules: `.claude/rules/design-faceplates.md`, skill `faceplate-design`. Text only:
no image is committed (owner, 2026-11-13). Every colour is a `theme.h` token,
named here as `kToken` and as the QML `Theme.token` the code uses. Sizes are px
at 1x; 1 dp = 1 px at 1x. The UI strings are English, as the rest of the
interface. No brand, product, model, artist or song name appears in any string,
tooltip, example or file name. A bridged plug-in is named by its own name in the
session, never by the platform it is bridged from.

## 0. What the window promises (help text, shown on Help)

> Bounce Mix writes the mix to one file in this session's Bounced Files folder.
> Choose the range, the format and the loudness, then Bounce. Offline renders at
> the speed this machine allows and does not play in real time, so it cannot drop
> audio the way a real-time bounce can. Real time plays the session and records
> what you hear, plug-ins included. If it drops audio, the file is kept and marked:
> it is never shown as clean, and the window says where the gaps are.

The help text replaces today's `bounceModeHelp` line. Today's wording says
"Offline is faster than real time". That is not measured yet (research section
"Findings in one page", and 1x was measured on a 32-chain serial case), so the
claim is removed with this spec.

## 1. Layout

Window: 420 px wide, fixed (moves by its title bar, as today). Side padding
`Theme.space3` (12), so the content column is 396 px. Blocks are separated by
`Theme.space2` (8); lines inside a block by `Theme.space1` (4). The window grows
down with its content. When it is taller than the room, the column scrolls
(Flickable), and the title bar stays fixed.

```
+--------------------------------------------------------------------+
| Bounce Mix – Selection 00:12.3 – 00:24.8                       [x] |  title row 22
| BOUNCE SOURCE [Main (Master)] [Output] [Selected tracks]  (unchanged) |
| RANGE    [Whole session][Selection][Loop range][Custom]            |  row 24
|          [Let effect tails ring out] [3] S                        |  row 24
|          WARM-UP [2] S                                            |  row 24
|          From 00:12.3 to 00:24.8.   File length 0:12.5            |  row 14
| RENDER   [Offline] [Real time]                                    |  row 24
|          Offline does not play in real time, so it cannot drop    |
|          out this way. Real time plays the session and records    |  text
|          what you hear, plug-ins included.                        |
|          [ ] Stop and discard on dropout        (Real time only)  |  row 16
| FILE     (unchanged: format, bit depth, rate, dither)             |
| SAVE TO  This session's Bounced Files folder.   [name field 24]   |
| LOUDNESS [Normalise] [-] -9 LUFS [+]                              |  row 24
|          Normalise applies one gain to reach the target and never |
|          raises peaks past -1 dBFS.                              |  text
| STEMS    (unchanged, BounceStemsBlock)                            |
| [=========progress 8=========]        Offline 2.4x real time      |  row 16
| [Bounce] [Cancel] [Dismiss]                                       |  row 24
| RESULT  (section 2.10; one panel, below the buttons)              |
| Refusal line (alarm), [Locate missing audio...]                   |
+--------------------------------------------------------------------+
```

The window is already at 500 lines (`BounceWindow.qml`). The build splits it (section
11): `BounceRenderBlock.qml` (MODE, the stop option, the speed), `BounceLoudnessBlock.qml`
(LOUDNESS and Override), `BounceResult.qml` (RESULT). Each file stays under about 500
lines. The on-screen order does not change with the split.

## 2. Parts and sizes

### 2.1 Title row and close

- Title: `Bounce Mix – <range label>`, `Theme.text`, `Theme.textTitle` (15),
  DemiBold. The range label comes from the RANGE plan (`range.label`), so the title
  says what will be bounced without reading down.
- Close `×`: `SButton` 22 x 20, `Theme.raised`. Closes the window; it does not cancel
  a bounce that runs (the bounce carries on, and its notice stays in the footer).

### 2.2 SOURCE, FILE, SAVE TO, STEMS

Unchanged by this spec. Their objectNames and sizes stay as in
`BounceSourceBlock.qml`, `BounceFileBlock.qml`, `BounceStemsBlock.qml` and
`BounceWindow.qml`. Real time is offered only for the Main source (section 5.1).

### 2.3 RANGE (on main, ADR-0302)

Four choices as `SButton` in one row: Whole session 104 x 24, Selection 104 x 24,
Loop range 104 x 24, Custom 72 x 24, `Theme.space2` apart. Selection and Loop
show "No selection" and "No loop range" and are disabled (`available` false) when
they are empty. Custom shows two `Field`s, START and END, 120 x 24 each, in the
session's time format; the hint line below them names the format. The summary
line is `Theme.textSecondary`, `Theme.textSmall`: "The whole session, from the
start to the end of the last region." or "From <S> to <E>.". When the range is
refused, the reason is in `Theme.alarm`, DemiBold, `Theme.textSmall`, in place of
the summary (`bounceRangeWhy`).

Tail: a toggle `Let effect tails ring out` (168 x 24) with a length field 56 x
24 and the unit `S`. Warm-up: a field 56 x 24 with `S`, hidden when the engine
lacks `mix.bounce.range` (the tail still works). The help line is
`Theme.textTertiary`, `Theme.textCaption`: "The file holds only the range plus the
tail. The engine plays the warm-up first and discards it, so plug-ins settle before
the start."

Code default, which the plan did not state: the tail is on for Selection, Loop and
Custom, and off for Whole session (`tail_on` when the tail is unset and the kind is
not Whole; `ui/qt/src/bounce_range.cpp`). This spec keeps that. The owner can turn
it on or off per bounce.

"File length 0:12.5" (`bounceRangeLength`, `Theme.text`, `Theme.textSmall`, tabular
figures) is the length the file will have, computed before the bounce. It is not a
measurement (section 2.10 covers the measured one).

### 2.4 RENDER: Offline, Real time, the reason, the stop option

Two `SButton`s, Offline 120 x 24 and Real time 120 x 24, with `Theme.space2`
between them. The active one is lit in `Theme.accent` with `Theme.textOnAccent`.
An unavailable one dims to opacity 0.45 and keeps its reason line (below).

The reason line sits under the buttons, `Theme.textSecondary`, `Theme.textSmall`,
wrapping. One line at a time, chosen by the rule in section 5.1. The help line
under it (`bounceModeHelp`) is `Theme.textTertiary`, `Theme.textCaption`.

`Stop and discard on dropout` is a checkbox row, 16 x 16 box plus a label
`Theme.text`, `Theme.textSmall`. It is shown only in Real time (the option is
refused offline). Default off. The plan says it is remembered with the other bounce
options; where those are kept is unverified (section 12).

Under Real time only, a machine line appears when the machine cannot protect the
capture: `Theme.caution`, `Theme.textSmall`, one line (section 5.3).

### 2.5 LOUDNESS (on main for the default; the owner rule pending)

The first state below is the one with no master chain; the owner state follows it.

Row, 24 px high, `Theme.space2` apart:

- `Normalise` `SButton` 96 x 24. Lit (accent) when on. Disabled when the window is
  in Stems mode (`eachOn`).
- `−` 24 x 24, `+` 24 x 24: steps of 1 LUFS, range -30 to -6 LUFS (`targetLufs`,
  today's guard), disabled at the ends.
- Readout 80 x 24: `Theme.sunken` well, `Theme.borderSubtle`, text `-9 LUFS`
  (`bounceTargetValue`, `Theme.text`, `Theme.textSmall`, tabular figures). Dimmed
  to opacity 0.45 when Normalise is off.

Hint under the row (`bounceNormaliseHint`, `Theme.textTertiary`,
`Theme.textCaption`): "Normalise applies one gain to reach the target and never
raises peaks past -1 dBFS: a mix without a limiter may end below -9 LUFS" (the figure follows the target). In
Stems mode: "Does not apply to one file each: stems are never normalised."

Default: on, -9 LUFS (owner, 2026-12-08).

Owner state, when the Master's last active insert is a mastering console that is
not bypassed, has a ceiling set and auto-level off (`master_loudness_owner()`, the
predicate of ADR-0318 section 8; the UI reads it, never re-implements it):

```
LOUDNESS   [Normalise]  off, disabled            [Override...]
Loudness set by the master chain (target -12 LUFS, -2 dBTP).
```

- `Normalise` off and disabled: `available` false, opacity 0.45 (the same token as
  the disabled stepper today). It is shown, not hidden, so the owner sees why.
- The target readout shows the chain's target, read-only, with no `−`/`+`.
- `Override...` is a secondary `SButton`, 104 x 24, at the row's right edge. It is
  off each time the window opens; it is never saved to the session.
- The line is `Theme.textSecondary`, `Theme.textCaption`.

Override on (after Override... is pressed):

```
LOUDNESS   [Normalise] on   [-] +1.8 dB [+]        [Remove override]
Chain -12.0 LUFS  +  override +1.8 dB  =  bounce -10.2 LUFS
Peaks may exceed the chain's -2.0 dBTP ceiling: the bounce caps sample peaks at -1 dBFS only.
```

- The override gain stepper is 24 x 24 `−` and `+`, steps of 0.5 dB, range -6.0 to
  +6.0 dB, with a readout 80 x 24 in the same well as the target readout. While the
  override is on, this stepper replaces the target stepper (the target is the
  chain's, and the summed line shows the result). Recommended default; the
  master-assistant designer confirms (section 10, Q6).
- The summed line (`Theme.text`, `Theme.textSmall`, tabular figures): chain
  integrated loudness, the override gain, the bounce result. When there is no
  Master Assistant report, it reads "Run Master Assistant to see the gain the
  override adds."; the bounce computes the real gain when it renders.
- The peak line appears in `Theme.caution` when the override gain is positive.
  A negative gain shows no warning: it is a turn-down.
- `Remove override` (104 x 24, secondary) returns to the owner state.
- The sent value is the chain's target plus the override gain (one `normalise=`
  word, section 3).

Change of owner while open: the status line shows once, in `Theme.textSecondary`:
"The master chain no longer owns loudness: Normalise is on again."

### 2.6 Progress and speed

The progress bar (on main) is 8 px high, `Theme.sunken` well, `Theme.borderSubtle`
border, radius 4, fill `Theme.accent`. Shown while Running only.

Speed sits on the same row, to the right, in `Theme.textSecondary`,
`Theme.textSmall`, tabular figures: "Offline 2.4x real time". Shown in Offline
only, from 10 % progress on, and never before there is a measured figure (section
5.6). Real time shows no speed (it is real time by definition).

### 2.7 Buttons row

Row of `SButton`s, 24 px high, `Theme.space2` apart:

- `Bounce` 96 x 24, or `Bounce in real time` 160 x 24 when Real time is on. Lit
  when available.
- `Cancel` 80 x 24, while Running.
- `Dismiss` 80 x 24, while a result exists. (On the result panel the close `×`
  does the same; the button stays on the buttons row for the held notice as on main.)

Start is available only when the source is ready, the range is ok, the engine can
bounce and nothing runs. A refused start shows the refusal below, not a silent
disabled button.

### 2.8 RESULT panel (one panel, under the buttons row)

The panel is one `Rectangle`: width 396, radius `Theme.radius` (4), fill
`Theme.sunken`, 1 px border (`Theme.borderSubtle` when OK; `Theme.caution` when
dropouts). Inner padding `Theme.space2` (8). It appears when a bounce ends (Done,
Done with dropouts, Failed, Cancelled) and stays until Dismiss or the next action.
The panel has no timer: nothing disappears by itself.

The panel is a separate component (`BounceResult.qml`, section 11) with four
variants. Variant names are used in the state table (section 4).

**Done (variant R-OK).** The file is clean. Lines, top to bottom:

```
+----------------------------------------------------------------+
| Saved: <file name>                                             |  13 DemiBold, text
| 0:12.5   -12.1 LUFS   peak -1.2 dBFS                           |  11 tnum, textSecondary
| /home/<user>/Sessions/<session>/Bounced Files/<name>.wav       |  11 textSecondary, selectable
| [Copy path] [Open folder] [Open file]                      [x] |  row 24
+----------------------------------------------------------------+
```

- Title line (`bounceResultTitle`): `Saved: ` + file name. Colour `Theme.text`.
- Measured line (`bounceResultMeasure`): duration, integrated LUFS, sample peak.
  Shown only when the engine sends them (section 10, Q2). Hidden, never filled
  with a placeholder that looks like a measurement.
- Path (`bounceResultPath`): the full absolute path, `Theme.textSecondary`,
  `Theme.textSmall`. Selectable (a read-only `TextInput`, selection fill
  `Theme.selectionFill`). It wraps to at most 2 lines; the full text is in the
  tooltip and in what Copy copies.
- Buttons: `Copy path` 96 x 24, `Open folder` 104 x 24, `Open file` 112 x 24, and the
  close `×` 22 x 20 at the top right of the panel.

**Done with dropouts (variant R-DROP).** The file is kept and flagged. It is never
called OK:

```
+----------------------------------------------------------------+
| Saved with 3 dropouts: the audio may be cut at these points.   |  13 DemiBold, caution
| This file is not a clean bounce.                               |  11, caution
| [01:12 disk] [02:40 audio device] [03:05 plug-in]              |  chips, list max 96 tall
| Showing 3 of 3 positions.                                      |  11, textTertiary
| Offline does not play in real time, so it cannot drop out      |  11, textSecondary
| this way: try Offline.                                         |
| /home/<user>/Sessions/<session>/Bounced Files/<name>.wav       |  11, textSecondary
| [Bounce again] [Copy path] [Open folder] [Open file]       [x]  |  row 24, wraps
+----------------------------------------------------------------+
```

- Border 1 px `Theme.caution`. Title in `Theme.caution`, DemiBold. The title
  carries the words; the colour is never the only cue.
- Count: "1 dropout" or "<n> dropouts" (exact count from the report).
- List (`bounceDropoutList`): one chip per listed position, in order, from the
  report's first positions (at most 256). Each chip is a `SButton`-like button,
  24 px high, minimum 56 px wide, text `<time> <kind>` in `Theme.textSmall`. The
  list is a Flow inside a `Flickable` capped at 96 px high, scrolling. The count
  line appears when the list is shorter than the count: "Showing the first 256 of
  1 340 positions."
- Kind words (section 5.3): `disk`, `audio device`, `plug-in`, `recorder buffer`,
  `late callback`.
- Hint (`bounceDropoutHint`): two forms, section 9.

**Failed (variant R-FAIL).** Shown when the bounce failed, or when it was stopped
by Stop and discard on dropout. No file, no path, no Open buttons:

```
| Bounce stopped at 01:12: the audio dropped out. Nothing was kept. |
| [Bounce again]                                                 [x] |
```

Colour: `Theme.caution` (the held-notice colour for Failed on main). A refusal is a
different thing and uses `Theme.alarm` (2.9).

**Cancelled (variant R-CANCEL).** One line, `Theme.textSecondary`: "Bounce
cancelled. Nothing was kept." and `[x]`.

**No file manager (fallback).** When `openUrl` returns false, the path stays and
is copied to the clipboard, and the line reads "No file manager on this system.
Path copied." in `Theme.textSecondary`. The Open buttons stay visible: the
handler is unknown until it is tried.

**Stems (variant R-STEMS).** "<N> files saved in <folder name>", then the folder
path, `Copy path`, `Open folder`. No `Open file`: there is one file per stem and
the folder is what the owner wants.

**Old engine (no capability `mix.bounce.dropouts`).** The line is the relative
path only, and the panel offers `Dismiss` only. It reads as no dropouts and no
absolute path, as the contract says.

### 2.9 Refusal and missing audio

- Refusal (`bounceRefusal`): `Theme.alarm`, DemiBold, `Theme.textSmall`, below the
  result panel, as on main. It is the engine's text, with the first letter
  capitalised. It stays until the next action.
- Missing audio (ADR-0301): the engine names every file that would leave a silent
  hole. The refusal text is the engine's; it names the files and their reason.
  "Locate missing audio..." (`bounceLocateMissing`, 24 px high, `Theme.raised`)
  opens the list (`MissingMediaDialog`) when the set is not empty. When every file
  is located, the next Bounce press is checked again by the engine; the refusal
  does not clear by itself.
- Long file lists in the refusal: the text wraps; past 4 lines it ends with "…" and
  the full list is in the Missing audio dialog.

### 2.10 Refusal of the range (on main)

`bounceRangeWhy` in `Theme.alarm`, DemiBold, in place of the summary (2.3). Start
stays disabled while the range is refused.

## 3. Controls

Parameter id is the wire key of `mix.bounce` (`contracts/api/include/sonora/api/bounce.h`)
where one exists. A UI-only value says so. Sizes are at 1x.

| control (objectName) | parameter id | range | unit | taper | px at 1x | colour token |
|---|---|---|---|---|---|---|
| Whole session (`bounceRangeWhole`) | `start`, `end` = 0 | choice | - | - | 104 x 24 | `accent` when active |
| Selection (`bounceRangeSelection`) | `start`, `end` | enabled when a selection exists | - | - | 104 x 24 | `accent` when active |
| Loop range (`bounceRangeLoop`) | `start`, `end` | enabled when a loop range exists | - | - | 104 x 24 | `accent` when active |
| Custom (`bounceRangeCustom`) | `start`, `end` | choice | - | - | 72 x 24 | `accent` when active |
| START field (`bounceRangeStart`) | `start` (UI text, sent as frame) | session time format, min 0 | session time | linear | 120 x 24 | `text`, well `window` |
| END field (`bounceRangeEnd`) | `end` (UI text, sent as frame) | session time format, after START | session time | linear | 120 x 24 | `text`, well `window` |
| Tail toggle (`bounceTail`) | `end` extended by the tail (UI folds it into `end`) | on, off; default on for Selection, Loop, Custom; off for Whole | - | - | 168 x 24 | `accent` when on |
| Tail length (`bounceTailLength`) | in `end` (UI only) | 0 and up, session time format | s | linear | 56 x 24 | `text` |
| Warm-up (`bounceWarmUp`) | `preroll` (frames) | 0 and up, clamped at frame 0; default 2 s | s | linear | 56 x 24 | `text` |
| Offline (`bounceOffline`) | `mode=offline` | enabled by the rule in 5.1 | - | - | 120 x 24 | `accent` when active; 0.45 when off |
| Real time (`bounceRealTime`) | `mode=realtime` | Main source only | - | - | 120 x 24 | `accent` when active; 0.45 when off |
| Stop and discard on dropout (`bounceStopOnDropout`) | `stop_on_dropout` | 0 or 1; default 0 | - | - | box 16 x 16, row 16 | `accent` check |
| Offline speed (`bounceSpeed`) | none (UI, from progress events) | from 10 % on | x real time, one decimal | - | text | `textSecondary` |
| Normalise (`bounceNormalise`) | `normalise=<LUFS>` (sent only when on) | on, off; default on | - | - | 96 x 24 | `accent` when on |
| Target − (`bounceTargetDown`) | `normalise` | -30 to -6, step 1 | LUFS | linear | 24 x 24 | `text` |
| Target value (`bounceTargetValue`) | `normalise` | read-only in owner state | LUFS | - | 80 x 24 | `text` in `sunken` well |
| Target + (`bounceTargetUp`) | `normalise` | -30 to -6, step 1 | LUFS | linear | 24 x 24 | `text` |
| Override... (`bounceOverride`) | none (UI state, off on open) | toggle | - | - | 104 x 24 | `textSecondary` secondary |
| Override − (`bounceOverrideDown`) | `normalise` = chain target + gain | -6.0 to +6.0, step 0.5 | dB | linear | 24 x 24 | `text` |
| Override gain value (`bounceOverrideValue`) | as above | read-only text, signed | dB | - | 80 x 24 | `text` in `sunken` well |
| Override + (`bounceOverrideUp`) | as above | -6.0 to +6.0, step 0.5 | dB | linear | 24 x 24 | `text` |
| Remove override (`bounceOverrideRemove`) | none | - | - | - | 104 x 24 | `textSecondary` |
| Summed line (`bounceOverrideSum`) | none (readout) | - | LUFS | - | text | `text`; peak line `caution` |
| File name (`bounceName`) | `name=<text>` | text, no line break | - | - | 396 x 24 | `text` in `window` well |
| Bounce (`bounceStart`) | the send | available by 2.7 | - | - | 96 x 24 (160 x 24 real time) | `accent` when available |
| Cancel (`bounceCancel`) | `mix.bounce_cancel` | while Running | - | - | 80 x 24 | `textSecondary` |
| Dismiss (`bounceDismiss`) | none | while a result exists | - | - | 80 x 24 | `raised` |
| Result: Copy path (`bounceCopyPath`) | none (clipboard) | - | - | - | 96 x 24 | `raised` |
| Result: Open folder (`bounceOpenFolder`) | none (`revealPath`) | - | - | - | 104 x 24 | `raised` |
| Result: Open file (`bounceOpenFile`) | none (`revealPath` of the file, section 5.4) | - | - | - | 112 x 24 | `raised` |
| Result: Bounce again (`bounceAgain`) | the same options and name | - | - | - | 104 x 24 | `raised` |
| Result close (`bounceResultClose`) | none | - | - | - | 22 x 20 | `raised` |
| Dropout chip (`bounceDropout_<i>`) | `dropout_at` (frame, file-relative), `dropout_kind` | 0 to file length; kind 0 to 4 | session time format | - | min 56 x 24 | `caution` text on `sunken` |
| Dropout count (`bounceDropoutCount`) | `dropouts` | 0 and up (exact) | - | - | text | `caution` |
| Result path (`bounceResultPath`) | `path` (absolute) | absolute, existing directory or file | - | - | text | `textSecondary` |
| Locate missing audio (`bounceLocateMissing`) | none | shown when the set is not empty | - | - | 24 px high | `raised` |

Notes on the table:

- Offline and Real time are the wire's `mode`; the RENDER block is the only place
  the owner chooses it.
- `normalise` is sent as one LUFS value. With the override on, the value sent is
  the chain's target plus the override gain. The engine caps sample peaks at -1
  dBFS whatever the value.
- A UI-only value is never sent. `preroll` is sent in frames, computed from the
  Warm-up field; `start` and `end` are frames.
- Positions in the report are frames of the bounced file, range start excluded.
  The session time of a position is `start + frame`. The chip shows the position
  in the file (what the owner hears in it); the click uses the session time (5.3).
- Every handler checks `available`. `SButton` is dimmed but still clickable when
  unavailable (its comment says so: the status line can say why), so an
  unavailable button must do nothing.

## 4. States

### 4.1 MODE

| State | Offline | Real time | Reason line (`bounceOfflineReason`) | Default |
|---|---|---|---|---|
| A. Main source, no active insert | on | on | none | Offline |
| B. Main source, active inserts, engine has `mix.bounce.offline_inserts`, none real-time only | on | on | none | Offline |
| C. Main source, an insert is real-time only (a bridged plug-in) | off, 0.45 | on | "'<name>' runs in real time only" | Real time |
| D. Main source, active inserts, engine without `mix.bounce.offline_inserts` (today) | off, 0.45 | on | "Offline does not run plug-in inserts on this engine. Real time is selected." | Real time |
| E. Bus or Tracks source | on | off, 0.45 | "Real time records the live main mix, so a bus or tracks bounce renders offline only." (`bounceRealTimeWhy`) | Offline |
| F. Bus or Tracks source with inserts (state of E, insert rule as B or D) | per the insert rule | off | the insert reason, or E's line when both apply (E first) | Offline |

Today's engine refuses Offline with any active insert ("offline bounce does not run
plug-in inserts; bounce in real time instead", `engine/control/src/bounce.cpp`).
Today's warning "Offline skips the active inserts ..." describes a bounce the
engine refuses. This spec removes that line: state D replaces it.

### 4.2 LOUDNESS

| State | Normalise | Target | Summed line | Hint |
|---|---|---|---|---|
| L1. Default (no master chain), Main or stems off | on, -9 LUFS | editable | none | normalise hint |
| L2. Stems mode (one file each) | off, disabled | hidden | none | "Does not apply to one file each: stems are never normalised." |
| L3. Owner: master chain owns loudness | off, disabled, 0.45 | read-only, chain's target | none | "Loudness set by the master chain (target -12 LUFS, -2 dBTP)." |
| L4. Owner, Override on, gain negative or zero | on, owner-set | override gain stepper | sum shown | none |
| L5. Owner, Override on, gain positive | on | override gain stepper | sum shown | sum + peak line in `caution` |
| L6. Override on, no Master report | on | override gain stepper | "Run Master Assistant to see the gain the override adds." | none |

### 4.3 RESULT

| State | Variant | Notice colour | Panel border | Actions |
|---|---|---|---|---|
| Idle, no bounce yet | none | - | - | none |
| Running | none (progress row) | - | - | Cancel |
| Done, clean | R-OK | `input` (Done, as on main) | `borderSubtle` | Copy path, Open folder, Open file, close |
| Done, dropouts | R-DROP | `caution` | `caution` | Bounce again, Copy path, Open folder, Open file, close; chips |
| Failed (incl. stopped by dropout) | R-FAIL | `caution` | `borderSubtle` | Bounce again, close |
| Cancelled | R-CANCEL | `textSecondary` | `borderSubtle` | close |
| Refused (before start) | none; refusal line | `alarm` | - | Locate missing audio... (missing audio only) |
| Done, no absolute path (old engine) | relative line | `input` | `borderSubtle` | close |
| Done, stems | R-STEMS | `input` | `borderSubtle` | Copy path, Open folder, close |
| Done, no file manager | R-OK + fallback line | `input` | `borderSubtle` | Copy path (copied), Open folder, Open file, close |

A dropout is never shown with the OK colour (`input`) or the word "Saved" alone.
The title of R-DROP names the dropouts.

### 4.4 Machine line (Real time only)

| State | Line |
|---|---|
| Memory not locked | "Real-time bounce on this machine may drop audio: memory is not locked." |
| No real-time scheduling | "Real-time bounce on this machine may drop audio: real-time scheduling is not granted." |
| Both | "Real-time bounce on this machine may drop audio: memory is not locked and real-time scheduling is not granted." |
| Neither | no line |

`Theme.caution`, `Theme.textSmall`. It never blocks the bounce.

## 5. Behaviour

### 5.1 Which mode is on, and why Offline is off

1. Real time is available only for the Main source. A bus or tracks source sets
   Real time off and selects Offline (state E).
2. A bridged (real-time-only) insert turns Offline off and selects Real time, with
   the engine's reason as the line: "'<name>' runs in real time only" (state C).
   The name is the plug-in's name in the session. When more than one insert is
   real-time only, the line names the first and adds "and <n> more run in real
   time only.".
3. Without `mix.bounce.offline_inserts` on the engine, any active insert turns
   Offline off with the line of state D.
4. Otherwise Offline is on and selected by default (state A or B).
5. A change in the source or the inserts while the window is open re-applies these
   rules; the selected mode changes only when the current one is turned off.

The stop option (`stop_on_dropout`) is refused offline; it is shown only in Real
time (2.4).

### 5.2 Loudness

Owner state, from the master predicate. The window never changes the master, and
the master never changes Normalise. Override is per opening: it is off each time
the window opens, and it is not saved. The sent `normalise` value is the chain's
target plus the override gain. When the bounce is Offline and no insert is active,
The master's own loudness target (-12, -2 dBTP) is the chain's; the bounce target
can be changed only through the override, never through the stepper in the owner
state.

Stems: Normalise is disabled, the target hidden (as on main).

### 5.3 Dropouts, their kinds and the positions

The report (ADR-0306) gives: the exact `dropouts` count; up to 256 positions as
`dropout_at` frames, in order; `dropout_kind` for each (0 to 4, same length); the
absolute `path`.

Kind words, in the UI, in this order of the contract:

| Kind | Contract name | UI word | Tooltip |
|---|---|---|---|
| 0 | Disk | `disk` | the disk did not keep up |
| 1 | AudioDevice | `audio device` | the audio device reported a missed buffer |
| 2 | Plugin | `plug-in` | a plug-in block came late, was refused or was removed |
| 3 | Tap | `recorder buffer` | the recorder's buffer was full |
| 4 | LateCallback | `late callback` | the backend reported a late callback |

A kind above 4 (a future kind) is named `audio`, as the contract's comment asks.

Clicking a chip moves the playhead to `start + frame` in the session (the
`transport.locate` command, `contracts/api/include/sonora/command.h`). It does not
play. Tooltip: "Move the playhead here. Nothing plays." Play is out of scope (the
plan, section 1 A).

Dropout hints (`bounceDropoutHint`):

- Offline is on (state A or B): "Offline does not play in real time, so it cannot
  drop out this way: try Offline."
- Offline is off: "Offline is not available here: '<name>' runs in real time only."
  (the reason of state C) or "Offline does not run plug-in inserts on this engine."
  (state D).

Stop and discard on dropout (on): the bounce ends at the first dropout as R-FAIL,
with its position. No file is kept and no path is sent.

### 5.4 Open folder, Open file, Copy path

- Open folder: `revealPath(<folder>)` opens the folder that holds the file, through
  the desktop's handler. The folder is validated in C++ before it is used: it must
  exist, be a directory, and its canonical path (symlinks resolved) must be inside
  this session's folder. `..` and a symlink out are refused. No shell, no
  `system()`, no `QProcess`.
- Open file: this spec sets a change to the plan (open question Q1). Default: the
  file is shown selected in the file manager, through the desktop's file-manager
  service (`org.freedesktop.FileManager1.ShowItems`, arguments are data). No program
  runs on the file itself. Without that service, the button opens the folder and
  the line reads "Opened the folder: the file is in it."
- Copy path: `copyToClipboard(<absolute path>)`. The button then reads "Copied"
  until the next action. No timer.
- The path copied is always the absolute path, not the elided text.

### 5.5 Missing audio

The bounce is refused before it starts when a clip it renders is silent (ADR-0301).
The refusal names the files and their reasons, as the engine wrote them. The
window keeps the refusal and the Locate button. Located files clear it at the next
press (the engine checks again).

### 5.6 Speed

The shell measures it from the progress events of the running bounce. The bounce
reports progress as thousandths of the whole (`permille`). The rendered audio so
far is `permille / 1000` times the file length (known from RANGE before the
bounce). The speed is that audio length divided by the wall time since the start.
Shown from 10 % on, one decimal, "x real time". Before 10 %, the row shows only
the progress bar. No speed is claimed before a measurement exists, and the number
is not predicted from the research.

The research measured 1x to 10x on the cases it ran and about 1x for 32 serial
chains under load. The speed text is for the owner to read, not a promise.

### 5.7 Window open and close

- On open: source Main, the range default (Selection when a non-empty selection
  exists, else Whole session), Offline or Real time by 5.1, Override off, no result
  shown. The Normalise choice and the target are kept while the app runs, as on
  main.
- Escape (proposed, Q7): closes the window when nothing runs and no text field has
  focus. It never cancels a bounce. Enter in the name field starts the bounce (on
  main).
- A bounce that runs survives the window's close; its end is the footer notice.

## 6. Keyboard and focus order

`SButton` has no keyboard handling on main (no `activeFocusOnTab`, no key
handler). The focus order below cannot work until the button takes focus and
activates on Space or Enter. The change is shared by every window that uses
`SButton`: it lands in its own commit, with a check of every window that uses it
(section 11).

Focus order (Tab goes down, Shift+Tab up), in the order of the columns in section 3:

| # | Control | Note |
|---|---|---|
| 1 | Close × | |
| 2 | Source choices (Main, Bus, Tracks) | |
| 3 | Range choices (Whole, Selection, Loop, Custom) | |
| 4 | START, END (only in Custom) | |
| 5 | Tail toggle, tail length | |
| 6 | Warm-up field | hidden when the engine lacks the range word |
| 7 | Offline, Real time | the disabled one is skipped |
| 8 | Stop and discard on dropout | only in Real time |
| 9 | File choices, bit depth, rate, dither | as on main |
| 10 | File name | Enter starts; Escape leaves the field |
| 11 | Normalise, target −, target + | owner state: Override... only |
| 12 | Override..., or override − / + and Remove override | |
| 13 | Stems choices | |
| 14 | Bounce | |
| 15 | Cancel (while Running) | |
| 16 | Dismiss (while a result exists) | |
| 17 | Result: dropout chips, in order | |
| 18 | Result: Bounce again, Copy path, Open folder, Open file | |
| 19 | Result close × | |
| 20 | Locate missing audio... | when shown |

When a bounce ends, focus does not move to the result. The owner keeps the place
in the form and Tab goes to the result. Focus ring: 1 px `Theme.accent` outside
the control. Text field: its border turns `Theme.accent` when it has focus (on
main).

Keys:

| Key | In the window | Note |
|---|---|---|
| Enter (name field) | Bounce | on main |
| Escape (name field) | leaves the field | on main |
| Escape (elsewhere) | closes the window when idle; nothing when Running | proposed, Q7 |
| Space or Enter (focused button or chip) | activates it | to add (SButton) |
| Space (in a field) | types a space | the field takes the key |

Ctrl+Z in a field undoes the text; elsewhere the session's undo is not consumed by
this window (as the Mix Assistant spec notes). No global shortcut is added for this
window.

## 7. Widths and layout

| Window width | Layout |
|---|---|
| 420 (fixed) | as the drawing in section 1 |
| Room shorter than the window | the column scrolls; the title row stays |

Result buttons in a Flow, 8 apart: in R-OK, `Copy path` 96 + `Open folder` 104 +
`Open file` 112 + 16 = 328 px, one row. In R-DROP, `Bounce again` 104 more makes
432 px, which is over the 396 px content width: the buttons wrap to a second row,
in the order listed. The close × stays at the panel's top right in all variants.

The chip list is a Flow in a `Flickable`, 396 px wide and at most 96 px high, with a
vertical scroll bar only when the list overflows.

Long path: wraps to 2 lines, then elides in the middle with "…". The tooltip and
Copy use the full path.

Long file name in the Done title: elides at the end, with the full name in the
tooltip.

## 8. Colour tokens and themes

Tokens are `theme.h` names with their QML names. Values are from `ui/qt/src/theme.h`
(dark). Contrast is computed from the sRGB values, not measured on a screen.

| Token (theme.h) | QML | Value | Used for | Contrast |
|---|---|---|---|---|
| kPanel | `Theme.panel` | `#1a1d22` | window surface | base |
| kSunken | `Theme.sunken` | `#0d0f12` | result well, progress well, dropout well | base for the rows below |
| kRaised | `Theme.raised` | `#252930` | buttons at rest | text on raised 12.21:1 (`text`) |
| kBorderSubtle | `Theme.borderSubtle` | `#2a2f36` | result border (OK), wells | |
| kBorderStrong | `Theme.borderStrong` | `#3a4048` | field borders | |
| kText | `Theme.text` | `#e8ebef` | title, saved file name, targets | 16.05:1 on sunken |
| kTextSecondary | `Theme.textSecondary` | `#a3abb5` | path, summary, speed, reason lines | 8.27:1 on sunken; 7.28:1 on panel |
| kTextTertiary | `Theme.textTertiary` | `#7c8590` | overlines, help lines, hints | 4.52:1 on panel; 5.13:1 on sunken (never on raised) |
| kAccent | `Theme.accent` | `#3fc1b0` | active choice, focus ring, progress fill, selection | 7.62:1 on panel |
| kTextOnAccent | `Theme.textOnAccent` | `#121417` | text on an active button | 8.32:1 on accent |
| kCaution | `Theme.caution` | `#e8b04b` | dropouts, Failed notice, peak line, machine line | 9.82:1 on sunken; 8.64:1 on panel |
| kInput | `Theme.input` | `#4cc38a` | Done notice | 8.66:1 on sunken; 7.63:1 on panel |
| kAlarm | `Theme.alarm` | `#ff5a5f` | refusals only (range, missing audio) | 6.29:1 on sunken; 5.54:1 on panel |
| kSelectionFill | `Theme.selectionFill` | `#333fc1b0` | path selection | text on it: `text` |

Colour meaning rules:

- `caution` means "read this": dropouts, a Failed bounce, the peak warning, the
  machine line. `alarm` means "the bounce will not run": a refusal. The two never
  share a surface in the same panel: a refusal is in the window, a dropout in the
  result panel.
- The title of a dropout result names the dropouts. A caution-coloured border with
  no word is not enough.
- No new token is added. Everything above exists in `theme.h`.

Themes: two themes, modern (saturated, the dark values above) and classic
(muted). The theme switch is not in code (`docs/design/tone-match.md` section 7
says the same), so the classic column waits for it. Proposed classic values for
the three meaning tokens, to be checked by the ui-engineer on a render and not
computed here: `caution` `#c9a66a`, `alarm` `#d9807f`, `input` `#7fb89a` (the
muted values that `tone-match.md` section 7 proposes for the same meanings).
Light column: not decided.

## 9. Exact text

Strings are English and exact (tests compare them). Placeholders in `<>`.

| Where | Text |
|---|---|
| Title | `Bounce Mix – <range label>` |
| Done title | `Saved: <file name>` |
| Done dropouts title | `Saved with <n> dropout(s): the audio may be cut at these points.` (singular "1 dropout") |
| Dropout note | `This file is not a clean bounce.` |
| Dropout count, long list | `Showing the first <256> of <n> positions.` |
| Dropout hint, Offline on | `Offline does not play in real time, so it cannot drop out this way: try Offline.` |
| Dropout hint, Offline off | `Offline is not available here: '<name>' runs in real time only.` |
| Stopped by dropout | `Bounce stopped at <time>: the audio dropped out. Nothing was kept.` |
| Cancelled | `Bounce cancelled. Nothing was kept.` |
| Stems done | `<n> files saved in <folder name>` |
| No file manager | `No file manager on this system. Path copied.` |
| Copy button after use | `Copied` |
| Open file fallback | `Opened the folder: the file is in it.` |
| Speed | `Offline <n.n>x real time` |
| Offline help (state A or B) | `Offline renders at the speed this machine allows. It does not play in real time, so it cannot drop audio the way a real-time bounce can.` |
| Offline help (state C or D) | `Offline does not run this session's plug-ins. Real time plays the session and records what you hear, plug-ins included.` |
| Offline reason, bridged | `'<name>' runs in real time only` |
| Offline reason, many | `'<name>' and <n> more run in real time only.` |
| Offline reason, no capability | `Offline does not run plug-in inserts on this engine. Real time is selected.` |
| Real-time reason, bus or tracks | `Real time records the live main mix, so a bus or tracks bounce renders offline only.` |
| Normalise hint | `Normalise applies one gain to reach the target and never raises peaks past -1 dBFS: a mix without a limiter may end below <target> LUFS.` |
| Normalise hint, stems | `Does not apply to one file each: stems are never normalised.` |
| Owner line | `Loudness set by the master chain (target -12 LUFS, -2 dBTP).` |
| Override summed line | `Chain -12.0 LUFS  +  override +1.8 dB  =  bounce -10.2 LUFS` |
| Override peak line | `Peaks may exceed the chain's -2.0 dBTP ceiling: the bounce caps sample peaks at -1 dBFS only.` |
| Override without report | `Run Master Assistant to see the gain the override adds.` |
| Owner changed | `The master chain no longer owns loudness: Normalise is on again.` |
| Machine line, memory | `Real-time bounce on this machine may drop audio: memory is not locked.` |
| Machine line, scheduling | `Real-time bounce on this machine may drop audio: real-time scheduling is not granted.` |
| Refusal, missing audio | the engine's text, first letter capitalised. One file: `The bounce would have silent holes: 1 audio file it reads is missing (<path>: <reason>); locate them or remove their clips first.` Two or more: `... 2 audio files it reads are missing (<path>: <reason>, <path>: <reason>); ...` |
| Range refusal | the engine's text (`range.why`) |

Note on the refusal: the engine's text reads "...; locate them or remove their
clips first". The window shows it as sent. The sentence is not reworded here.

## 10. Open questions (each with the recommended default)

| # | Question | Recommended default |
|---|---|---|
| Q1 | "Open file" (owner's request) against the plan's "open the folder, never the file" (ui.bounce_result section 1 A) | "Open file" shows the file selected in the file manager through `FileManager1.ShowItems`, which runs no program on the file. Without that service it opens the folder. The owner decides; if the plan's rule is kept, the button is removed and the path and Copy stay |
| Q2 | Duration and LUFS are not in `bounce_report.h` (the wire carries only the line, the dropouts and the path). `BounceResult` has `frames`, `integrated_lufs`, `peak_dbfs` in the engine | An additive word in the report (for example `frames=`, `lufs=`, `peak=`) through an amendment asked of the contract's owner (ADR-0306). Until then the measured line is hidden |
| Q3 | Stems: `stems.h` gives only the folder relative to the session ("Bounced Files/<name>"), no absolute path | The shell joins the session folder it knows with the relative folder and validates it as in 5.4. If the shell does not know the session folder, Open folder is hidden and the relative path is shown |
| Q4 | Clicking a dropout: move the playhead, or play from there | Move the playhead to `start + frame`; no play (play is out of scope, plan section 1 A) |
| Q5 | Speed figure: shown when | From 10 % of progress; the shell computes it; no figure before |
| Q6 | Override gain range and step; the stepper replaces the target stepper in the override state | ±6.0 dB, 0.5 dB steps; the master-assistant designer and the DSP engineer confirm (the 1118 drawing shows the target stepper, which this spec does not keep) |
| Q7 | Escape | Closes the window when idle; never cancels a bounce |
| Q8 | Focus after a bounce ends | Does not move; Tab reaches the result |
| Q9 | The tap's word | `recorder buffer` (the tooltip says what it is); "tap" is internal |
| Q10 | Stop and discard on dropout: where it is remembered | Like the other bounce options (plan section 6); where they are kept is unverified |
| Q11 | Bounce again with the same name: does the engine overwrite or number the file | Re-submit the same options and name, as the plan says. Whether the engine numbers the file is unverified |
| Q12 | Window height when the dropout result is long | The column scrolls; the title row stays |
| Q13 | Which numbers are in the footer copy (the held notice) | One short line: "Bounce saved: <file name>" or "Bounce saved with <n> dropouts: not a clean file.". Where the footer draws it is not in the QML of this window (unverified) |

## 11. Handoff

Who builds what. Engineers read this section and the sections they own.

- `ui-engineer` (sonnet, med; the plan's slice A1, A2):
  - Split `BounceWindow.qml` (500 lines now) into `BounceRenderBlock.qml`,
    `BounceLoudnessBlock.qml`, `BounceResult.qml`, each under about 500 lines.
  - Implement the MODE rule of 5.1 and the states of 4.1, the LOUDNESS states of 4.2
    (owner state reads the master predicate, per ADR-0318 section 8), the RESULT
    variants of 2.8 and 4.3, the speed of 5.6 and the machine line of 4.4.
  - C++ shell: `revealPath(path)` and `copyToClipboard(text)` (ui.bounce_result
    section 6), `bounceResultPath`, `bounceDropouts` (seconds, formatted in QML in the
    session's time format), the speed from the progress events, the offline reason
    from the bounce-check reply.
  - `SButton`: `activeFocusOnTab` and Space/Enter activation, in its own commit, with a
    check of every window that uses it. Guard every handler with `available`.
  - Objects names from section 3, so the QML tests can find them.
- `engine` (`rt-engineer`, per the plan): the dropout record and the policy (plan
  slice B2); the contract amendment for the measured line (Q2) asked of the contract's
  owner, not a side edit; the stems folder path (Q3) if the shell cannot derive it.
- `dsp-engineer`: confirms the override range and step (Q6) and the normalise value
  rule (the sent value is target plus override, capped at -1 dBFS peaks).
- `tester` (sonnet, med; slice A3): QML tests with a fake shell, in `ctest -L ui`:
  - RANGE: default with and without a selection, Loop greyed with none, Custom parsed
    in each time format, invalid text disables Bounce (exists in part on main).
  - MODE: states A to F; Offline disabled never sends mode=offline; the reason text
    exact.
  - LOUDNESS: owner state disables Normalise and shows the line; override on shows the
    summed line; a positive gain shows the caution line; the sent `normalise` value.
  - RESULT: R-OK shows path, Copy and both Open buttons; R-DROP shows the count, the
    kind words, the list, the hint and no OK colour; R-FAIL has no path; `revealPath`
    refuses a path outside the session, a file, empty, missing, `..`, a symlink out;
    no file manager gives the fallback line and keeps Copy.
  - Keyboard: the focus order of section 6 with a fake shell.
- Designer (this spec): no code. Re-open this spec when a state changes.

## 12. Unverified

- Font metrics: the widths assume Inter, with DejaVu Sans as the fallback (both are
  `theme.h` names; no metric was read off a render). A wider fallback can wrap a
  reason line to a third line and change the panel's height.
- Panel heights in 2.8 are estimates from line counts. The layout measures them;
  nothing here is measured.
- Contrast values are computed from the `theme.h` hex values, not read off a render.
  The classic column is not computed (section 8).
- DPI: all sizes are at 1x. The layout is not checked at 1.5x or 2x.
- Render cost: no texture is added. The chip list can hold up to 256 items; a Flow in
  a Flickable creates them lazily in Qt, but the cost of 256 chips with their text
  is not measured.
- Speed: the figure is computed from progress events; its accuracy during a real
  render, and whether the progress events arrive evenly, are not measured. The
  research gives no figure for the whole bounce (the sink, decoding and writing were
  not in its benches).
- Stems: `stems.h` gives the folder only; whether the shell can derive the absolute
  folder (Q3) is not checked against the running app.
- Protocol and capability: the result depends on protocol 109 and
  `mix.bounce.dropouts` (PR #1131, not on main). The offline reason depends on
  `mix.bounce.offline_inserts` (ADR-0305, pending). The state of the window without
  those words is specified (states D and the old-engine variant); the new states are
  not run against a real engine.
- The master-assistant predicate (`master_loudness_owner()`) is on PR #1118's design,
  not in code on main.
- Real-time behaviour under load (dropouts, the machine line's accuracy): the spec
  shows the states; no bounce was run for this spec.
