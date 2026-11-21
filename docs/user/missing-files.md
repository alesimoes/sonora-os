# Missing audio files

## What it is

If one audio file of a session cannot be opened (deleted, moved, unreadable,
not a WAV), the session still opens and plays. The clips that use that file
play silence. Every other clip, track, bus and plug-in plays as edited
(ADR-0301).

## How to use it

1. A warning names each missing file: its name, how many clips use it, the
   reason and the path where Sonora expected it. With more than 5 files, one
   line gives the count instead.
2. For each file choose:
   - **Locate...** Pick the file in the browser inside the dialog (Up goes to
     the parent folder). A file from outside the session folder is copied into
     the session's `Audio Files/` folder, and the clips use the copy.
   - **Skip.** The file stays missing and its clips stay silent. Dismissing
     the warning is the same as Skip. Skipped files stay in the list, dimmed.
3. **Undo Locate** in the dialog takes the last Locate back.

If you copy the file back by hand into its old place, it plays again at the
next edit and leaves the list.

## Limits

- Locate is not part of Ctrl+Z. Use Undo Locate in the dialog.
- Locate is refused while a take is recording.
- Bounce and stems are refused while a clip they would render is silent
  because of a missing file. The refusal names the files, and the Bounce
  window has a "Locate missing audio..." button. Recording is never refused
  for this.

## What it does not do

- It does not search your disks for the file.
- It does not delete clips or change your edit.
- Skip does not make the silence go away.
