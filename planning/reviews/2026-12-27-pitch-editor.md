# Vocal pitch editor review, 2026-12-27

Every command of the note editor (`ui/pitch`, `ui/qt/src/pitch_*`,
`common/pitch`, `engine/pitch`), as it was on `integration/2026-12-27` and what
`feat/pitch-editor-overhaul` does about it.

**How it was checked:** by reading the source. Nothing was built, run or
listened to, on either side. The new code and its tests are **unverified**
until the combined build. Only the time warp was measured, as a Python
prototype on synthetic voices (figures in ADR-0398).

## Why it felt broken

1. **Fifteen controls start grey.** -1, +1, Split, Join, Add vibrato and all
   dials waited for a selected note. Rate, Depth, Delay and Attack also waited
   for Add vibrato. Split and Join went grey again with several notes selected.
2. **It could lock for good.** If the engine stopped or the link dropped during
   Apply, the reply never came and every control stayed disabled until the
   editor was opened again.
3. **There was no timing at all.** Notes moved up and down only.
4. **The only way to hear an edit was to apply it.**

## Inventory

| Command | Before | Now |
|---|---|---|
| Open (region menu, insert menu, Clip menu) | Greyed for low male voices: the voice test ignored pitch under 100 Hz | From 75 Hz; noise, chords and silence still refused with the reason |
| Analysis, note detection | Works | Unchanged; sung vibrato rate and depth now shown |
| Select, All, box, Ctrl/Shift-click | Works | Unchanged; no selection means all notes |
| Drag up/down, -1/+1, drag snap | Works; buttons greyed without a selection | Always on |
| Drag sideways, drag an edge | Missing | New: move, change length |
| Split | One selected note only | Also the note under the last click |
| Join | One selected note only | Also several selected notes |
| Centre, Drift, Sung vib, Glide, Formant, Gain | Greyed without a selection | Always on |
| Rate, Depth, Delay, Attack | Greyed until Add vibrato; could not change a sung vibrato's rate | Always on; start from the sung vibrato and replace it |
| Key, scale | Work; no way back to the detected key | **Found key** |
| Correct to key, amount | Always all notes, overwriting hand-placed ones | The selection, or all |
| Align to grid or track, amount, refuse per note | Missing | New: shown first, moved only on **Move** |
| Timing % per note | Missing | New |
| Undo edit | Works | Unchanged |
| Redo edit | Key only | Button |
| Listen / As sung | Missing | New, before Apply |
| Play | Always from the region's start | From the selected note, or what is shown |
| Reset | Works, but a tuned region could not then be applied back to as sung | Reset, Apply gives the take back |
| Apply | Over 512 notes refused, with advice that could not be followed | 1500 notes |
| Zoom, scroll, Fit, Stop, Close | Work | Unchanged |

The original take is never written: every Apply renders a new copy from it.

## Still limited

- A region made of more than one file, or with its channels shuffled, is
  refused: consolidate it first.
- One voice only. Harmonies on one track are refused.
- Aligning to a track needs clear attacks (drums, plucked parts).
- Listening on real vocals has not been done. The points to listen to first:
  a note stretched past 1.5 times, consonants at a moved note's start, and a
  reshaped vibrato.

## Real-time correction

It exists: **AS Tuner**, an insert (`plugins/native/tuner`), measured in
`2026-12-27-usability-space-mod.md`. It corrects live and keeps the formants; it has no per-note
editing and no formant shift. No new insert is needed; a formant shift in AS
Tuner is the one addition worth a task.
