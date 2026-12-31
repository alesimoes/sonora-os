# AS Loudness - visual and binding spec (slice C)

Plan: `planning/plans/loudness-monitor.md`. Decision: ADR-0354. Rules:
`.claude/rules/design-faceplates.md`.

Status: written, not built. Nothing here has been compiled or run; the
goniometer's render cost is the ADR's open measurement.

Original drawing: no photo, screenshot, logo or font file is added, and no
maker, brand or model number appears in code, strings or docs. The unit is the
**AS Loudness**; the owner's references were the feature set and the general
look of a hardware loudness meter only. Colours are the theme's tone tokens
for state (`Theme.accent`, `toneWithin`, `caution`, `alarm`) and the dark
faceplate's own greys and amber for the lettering and the lit figures.

## 1. The window

`ui/qt/qml/loudness/LoudnessMonitorWindow.qml`, a floating rectangle over the
Edit or the Mix window like the Mix Assistant, `z: 8`, hosted by a Loader in
`Main.qml` that is active only while the window is open.

- Header (36 px): the title `AS Loudness`, the source selector, the cross.
  Dragging the header moves the window, kept inside the main window.
- Corner grip at the foot: resizes, minimum 760 x 520, kept inside the main
  window. The Loader keeps place and size while the program runs; they are
  not saved across runs.
- The cross closes the window and sends the source Off (the engine's tap
  costs nothing when off).
- A held notice under the header (red surface, `Theme.alarmSurface`) shows
  a refusal until the model clears it, and "not available in this build"
  when no monitor model is wired. It is never the 2.5 s status line.
- Opens from Setup > AS Loudness (the app has no Window menu; the floating
  windows are in Setup), from the loudness screen's "AS Loudness..." button
  (master), and from the Track menu's "Monitor loudness" (that track).

## 2. The faceplate

`AsLoudnessFaceplate.qml` on a `FacePanel` (brushed dark sheet, four screws,
no rack ears). Left column 42 % of the width, right column the rest.

Left, top to bottom:
- Goniometer (`GoniometerView.qml`): square scope on a near-black well. The
  graticule is the guide: vertical line = correlation +1 (mono, M), horizontal
  line = -1 (out of phase, S), diagonals L and R, circles at full and half
  scale. The dots are `Goniometer` (`src/goniometer_item.*`), 2048 at most,
  green, brightness = persistence. With the engine gone or the source Off the
  scope is empty and says NO SIGNAL.
- Balance L/R and Balance M/S, centre-zero bars, dB.
- Correlation (`CorrelationNeedle.qml`): a cream-dial needle over -1 .. +1
  (red zone under 0) and beside it the last 60 s as a trace with the alarm
  threshold dashed across. "No reading" parks the needle on its stop and
  prints a dash; the middle of the scale means a wide stereo signal.

Right, top to bottom:
- Three lit figures (`LedFigure.qml`): Integrated (LUFS, amber, `caution` when
  off target), Range (LU), True peak (dBTP, red when over).
- Momentary and Short-term bars (`LedBarMeter.qml`), 54 segments from target
  - 18 to target + 9 LUFS, white tick on the target, segment colour by
  distance to it (blue under, green within the tolerance, amber over, red 3 LU
  over).
- Loudness histogram (`LoudnessHistogramView.qml`): x in LUFS, bar = share of
  time in percent, target line and tolerance band, the tallest bar's share
  printed. Range follows the data, never under 20 LU.
- Dynamics over time (`DynamicsGraphView.qml`): short-term loudness (green,
  left scale LUFS) and running range (amber, right scale 0-20 LU), newest at the
  right edge.
- Alarm lamps (`AlarmLedRow.qml`) and the RESET button (`FaceButtons`). Each
  lamp prints its rule under it: over target ("above -22.0 LUFS"), true peak
  ("above -1.0 dBTP, held"), phase ("below 0.0 for 3 s"). Visual only; no
  sound. Offline every lamp is dark and says "no reading".

Every figure carries its unit; a reading that is missing is `--` in a dim
colour, never zero.

## 3. What the QML binds to

All names are read in one file, `loudness/MonitorBinding.qml`; the views take
plain values. Names the monitor model (`ui/qt/src/loudness/`,
`monitor_source_model`) is expected to expose, each optional (a missing one
reads as "no reading"):

| Name | Type | Used for |
|---|---|---|
| `live` | bool | tap frames are fresh |
| `sources` | list of `{kind, id, label}` | selector: off, master, bus, track |
| `sourceKind`, `sourceId`, `sourceLabel` | string, int, string | current source |
| `selectSource(kind, id)` | method | sends SetLoudnessMonitorSource |
| `reset()`, `canReset` | method, bool | ResetLoudnessMonitor |
| `refusal` | string | held notice |
| `scope` | QObject | answers `copyPoints()` as flat x, y, intensity |
| `correlation`, `correlationHistory`, `correlationStepSec`, `correlationSpanSec` | double, list | needle and trace |
| `histogramBins`, `histogramFirst`, `histogramStep` | list, double | histogram |
| `dynamicsShortTerm`, `dynamicsRange`, `dynamicsStepSec` | list, double | dynamics graph |
| `alarmOverTarget`, `alarmTruePeak`, `alarmCorrelation` | bool | lamps |
| `alarmCeilingDb`, `alarmCorrelationBelow`, `alarmCorrelationHoldSec` | double | lamp rules |
| `tick` | int | repaint when it changes |

The readings come from `LoudnessModel` (existing names: `alive`,
`integratedText`, `momentary`, `shortTerm`, `rangeText`, `truePeakText`,
`truePeakOver`, `targetLufs`, `toleranceLu`, `verdict`, `balanceLr`,
`balanceMs`, `correlation`, `canReset`, `refusal`, `reset()`), which must
follow the monitored source.

## 4. Goniometer item

`Goniometer` (QML name), `GoniometerItem`: a QQuickItem with one vertex-colour
geometry node, 4 vertices and 6 indices per dot, 2048 dots = 8192 vertices.
Properties: `source`, `color`, `dotSize`, `live`. `refresh()` fetches
`copyPoints()` from the source on the GUI thread; the window calls it from a
16 ms timer while it is visible and live. It draws nothing on the software
scene graph (the shell already says meters are unavailable there). Cost is
unmeasured (ADR-0354 Unverified).

## 5. Not here

Editing the alarm thresholds, saving the window's place across runs, a
strip's meter click as an entry point, sound. The Track menu is the only
strip entry; the Mix strips have no context menu of their own yet.

## 6. Reference view (ADR-0419)

A Meters | Reference switch in the header; the Source field is the meters' and
hides in Reference. Left, 190 px: the reference list (path field, Add
reference, one row each with on/off, name, length or note, remove). Right:
Reset, Last 10 s, the level-match figure; the held notice; the state line in
words; the curves (35 % of the height) and the difference under them, on the
same logarithmic axis (30 Hz to 15.4 kHz). Excess is `alarm`, missing is
`kindAudio`, solid from 1.5 dB and faint below. Region labels go outwards
from their peak and step aside rather than overlap. A curve with no data is
not drawn; nothing is drawn as zero. Add reference is the primary action
(filled `brand` once `SButton` has `primary`).

With sources measured, the stacked shares sit under the difference, on the
same axis, with a legend: the five
largest in their track or bus colour, the rest "Other" in grey.
