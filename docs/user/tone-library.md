# Shared tone library

Português: [tone-library.pt.md](tone-library.pt.md)

## What it is

One place per user, on this machine, for amp captures (`.nam`) and cabinet
impulse responses (`.wav`) you got from outside Sonora. You import a file once
and it is there for every session and every track. The same file is never
stored twice.

## What works today

Checked on 2026-11-29.

| Part | State |
|---|---|
| The library folder, import, checks, list, search, rename, remove | works, from a terminal (`sonora-tonelib`) |
| **Import...**, **Import folder...** and drag and drop in the Tone Match Library tab, with the licence and origin | built and tested automatically; not yet checked on screen by a person |
| Search, rename, **Remove** (asks first when the session uses the item) and **Re-link...** in the same tab | same |
| Choosing a library item in the **AS Amp** or **AS Cab** panel | built and tested automatically with a scripted engine; not yet checked on screen by a person |
| A dialog at session open when the session names a capture or response it does not hold | same |

So you can build your library, choose from it in the amp and the cabinet, and
repair a session that lost a file. What nobody has done yet is use these two
new screens by hand in the running application; if one misbehaves, the
terminal tool and the Library tab still do everything except the choosing.

## In the Tone Match window

1. Open Tone Match on a guitar track and choose the **Library** tab. Go to
   **IMPORTED CAPTURES AND RESPONSES** at the bottom.
2. Say what the licence is: **Own**, **CC**, **MIT**, **Other** or
   **Unknown**. You may add a note ("CC BY 4.0") and where the files came
   from. This is written on each item. If you do not know, leave **Unknown**.
3. Bring the files in, any of three ways:
   - **Import...**: choose one or several `.nam` and `.wav` files.
   - **Import folder...**: choose a folder; every `.nam` and `.wav` in it and
     in its subfolders is imported.
   - Drop files or a folder on the box that says "Drop .nam and .wav files".
4. A report lists every file. A refused file says why and what to do next
   (see "What is checked"). The report stays until you press **Dismiss**.
5. Below are **Amp captures** and **Cabinet responses**. Type in **Search by
   name** to filter. To rename, click the name, type, press Enter.
6. **Remove** deletes the item. If an insert of the open session uses it,
   Sonora asks first: **Remove** or **Keep**. The session keeps its own copy,
   so it still plays here.
7. An item marked FILE MISSING shows **Re-link...**. Point at the file; it is
   taken only if it is exactly the same file.

## In the amp or the cabinet panel

1. Put **AS Amp** or **AS Cab** on a track and open the insert.
2. At the top of the panel is **AMP CAPTURE** (or **CABINET RESPONSE**). It
   says what is loaded: "Loaded: Built-in" at first. That is the capture (or the
   cabinet response) built into the plug-in, which plays until you choose one.
3. The list shows your library's captures (for the amp) or responses (for the
   cabinet), with the format and the licence you wrote. Type in **Search by
   name** to narrow it.
4. Click an item. While the plug-in loads it the line says "Loading..."; then
   it says "Loaded:" and the item's name, and the item is outlined.
5. The amp has a second list, **CABINET RESPONSE**, for its own cabinet: it is
   heard with the amp's **Response** control at **own**, with **Head** off or
   on a head.
6. **Built-in** unloads it. The amp or cabinet then plays its built-in sound
   again: the amp a tube drive stage, the cabinet a closed 4x12-style speaker
   response. Use the insert's bypass to pass the signal through.

If the list is empty, the panel says so and where to import: Tone Match,
**Library** tab. If an item is greyed, its file is missing: re-link it in that
tab. If the plug-in refuses a file, a notice stays on screen with the reason,
and what was loaded before keeps playing.

| The notice says | What to do |
|---|---|
| over the class E budget | The capture is too heavy for this machine in real time. Choose a lighter one. |
| stop the take first | Stop recording, then choose again. |
| this engine does not offer it | The engine is older than the window. Update Sonora. |

When you save, the session keeps its own copy of the chosen file, named by its
sha256, in `Plugin Files`. So the session plays on a machine that does not
have your library.

## When a session's file is missing

If you open a session and a capture or response it uses is not in the session
folder (the folder was copied without `Plugin Files`, or a file was deleted),
the session still opens and plays. The affected plug-ins pass their signal
through, and a dialog lists what is missing: the track, the plug-in and the
file name.

For each item you can:

- **Use "name" from the library**: shown when your library has exactly the
  same file. One click.
- **Locate...**: point at the file on disk.
- **Locate and add to library...**: the same, and the file is also added to
  your library (licence marked unknown; edit it in the Library tab).
- **Later**: close the dialog. Nothing changes; the plug-ins keep passing the
  signal through.

A file is accepted only when it is exactly the file the session used (Sonora
compares the sha256). A different file is refused with "is not the file this
session used". To use a different capture on purpose, open the insert and
choose it in the panel instead.

After a file is accepted the item leaves the list. Save the session so it
keeps its copy again.

## Where the files are

| System | Folder |
|---|---|
| Linux | `~/.local/share/sonora/tonematch/library` (or `$XDG_DATA_HOME/sonora/tonematch/library`) |
| Windows | `%LOCALAPPDATA%\sonora\tonematch\library` (path defined; not tested on Windows) |

`SONORA_TONE_LIBRARY_DIR` chooses another folder. `sonora-tonelib where`
prints the one in use.

Inside: `nam/<sha256>.nam` and `ir/<sha256>.wav`, each with a
`<sha256>.card.json` beside it. The card holds the name, the licence and origin
you gave, the format, the sample rate and the size. The name is in the card,
never in the file name.

## Import

    sonora-tonelib import --licence cc --licence-text "CC BY 4.0" \
        --origin "https://example.org/pack" my-capture.nam my-cab.wav
    sonora-tonelib import --licence unknown ~/Downloads/ir-pack/

- Give files, or a folder (every `.nam` and `.wav` under it is imported).
- `--licence` is one of `own`, `cc`, `mit`, `other`, `unknown`.
  `--licence-text` and `--origin` are free text. With no `--licence` the item
  is marked unknown.
- `--name` names a single file. Otherwise the file's own name is used.
- Importing the same file again changes nothing and says "already in the
  library".

## What is checked

**Amp captures (`.nam`).** Sonora reads standard WaveNet and LSTM captures,
file format 0.5.x and 0.6.x. A file in a newer format is refused with this
advice: download the same profile in the earlier standard format, which
download sites often label **A1**. A newer-generation file (often labelled
**A2**) will not load. A damaged or half-downloaded file is refused and you
are told to download it again.

**Impulse responses (`.wav`).** Plain WAV, PCM or float. A compressed WAV, a
cut file or anything over 30 seconds is refused. The import also tells you
what the cabinet will do when it loads the file:

- it uses the first channel of a stereo file;
- it uses the first second and fades the cut;
- it resamples the file to the session's rate.

The file itself is stored unchanged.

A refusal always says the cause and what to do next. Nothing of a refused
file is kept.

## List, search, rename, remove

    sonora-tonelib list
    sonora-tonelib list ir --search 4x12
    sonora-tonelib rename 3fa9c1 "Crunch, neck pickup"
    sonora-tonelib remove 3fa9c1 --yes

The first letters of the sha256 are enough when they name one item. `remove`
needs `--yes`, because the terminal tool cannot see which sessions use an
item. An item whose file has gone is still listed, marked FILE MISSING;
importing the same file again brings it back.

## Using an item in another session or track

The library keeps one copy. A plug-in that loads an item reads that copy, so
two tracks, or two sessions, share it without duplicating it. When a session
is saved, Sonora's normal rule for plug-in files applies: the session keeps
its own copy under `Plugin Files`, so it still opens on a machine without your
library (see [Missing audio files](missing-files.md) for how Sonora treats
files it cannot find).

## Where to get files, and the licence

These are other people's sites and files. Sonora does not ship, bundle or
endorse any of them, and none of their files are in Sonora's package or
repository.

- Amp captures: TONE3000 hosts `.nam` captures. Choose the **A1** download of
  a profile, not A2.
- Cabinet responses: free packs such as the Origin Effects IR Cab Library and
  faIR.

**Check the licence of every file before you use it in work you publish.**
Each uploader or maker sets their own terms. Some allow commercial use, some
do not, and some say nothing. "Free to download" is not a licence. Record what
you found with `--licence` and `--licence-text`: the list shows it beside each
item. When you cannot find a licence, import as `unknown` and treat the file
as personal use only. See [Model licences](model-licences.md).

## What it does not do

- It does not download anything. You bring the files.
- It does not convert a newer-format capture to the older format.
- It does not decide whether you may use a file. It records what you tell it.
- It does not train or copy a capture from someone else's plug-in or record.
