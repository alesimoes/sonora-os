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
| **Import...** button and drag and drop in the Tone Match Library tab | not built yet |
| Choosing a library item in an amp or cabinet panel | not built yet |
| "Missing model" prompt when a session names a file this machine lacks | not built yet (the library can already re-link a file by its sha256) |

So today you can build and manage your library, but no panel picks from it
yet. This page will change when the buttons arrive.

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
