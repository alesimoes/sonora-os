# logic.loop_browser: stretch timing and free loop packs (2026-11-15)

Answers the two open questions in `planning/plans/logic.loop_browser.md` §12
(plan branch `origin/plan/batch-c`). Video and HRTF questions were dropped by
the owner (out of scope for now).

## 1. Can the elastic renderer stretch 60 s in about 1 s?

**No, not with Rubber Band's offline engine as `rubberband_stretcher.cpp`
configures it.** Only Varispeed (plain resample) meets it.

Measured here, not from a spec:

- Machine: 11th Gen Intel Core i7-11800H (16 threads), Ubuntu, Linux 7.0.0-43.
  Rubber Band 4.0.0 (`librubberband-dev` from apt), g++ -O2, one thread (the
  adapter is single-threaded: offline, `OptionChannelsTogether`).
- Load caveat: the host was busy with other agents (load average about 21 on
  16 threads) during the run, so every figure is pessimistic, perhaps by 1.5x
  to 2x. Even divided by 2 only Rhythmic at ratio 0.5 comes near 1.5 s. Rerun
  on an idle machine before drawing a hard line.
- Input: 60 s stereo 48 kHz synthetic (two sines, noise, a transient every
  0.5 s), through the real adapter `engine/elastic/src/rubberband_stretcher.cpp`
  with a two-marker `WarpMap` (`{1,1}`, `{n-1, n*ratio-1}`). Not the CMake
  target (a full build of `sonora_control` was not run; the adapter and
  `common/stretch/src/warp_map.cpp` were compiled directly):

      INC=$(ls -d common/*/include engine/*/include contracts/api/include | sed 's/^/-I/')
      g++ -std=c++17 -O2 $INC bench.cpp engine/elastic/src/rubberband_stretcher.cpp \
          common/stretch/src/warp_map.cpp common/stretch/src/fake_stretcher.cpp -lrubberband

  (`bench.cpp` calls `elastic::library_stretcher()` and times `process()`.)

| ratio (out/in) | Polyphonic (R3 finer) | Rhythmic (R3 faster) | Monophonic (R3 finer, formant) | Varispeed |
|---|---|---|---|---|
| 1.2 (120 to 100 BPM) | 11.4 s | 3.0 s | 13.1 s | 0.11 s |
| 0.5 | 7.9 s | 3.2 s | 8.9 s | 0.04 s |
| 2.0 | 14.2 s | 5.3 s | 18.7 s | 0.19 s |

Output lengths were exact (3456000, 1440000, 5760000 frames at ratios 1.2,
0.5, 2.0).

Side findings:

- Rubber Band printed `ignoring key-frame mapping from chunk to sample: (0, 0)`
  for Rhythmic on stderr. Harmless to length but it logs; the adapter maps a
  marker at chunk 0 that the library rejects. Worth a look by the elastic owner.
- `WarpMap::set(source_length, ...)`: first argument is the region length in
  frames, not the sample rate; a marker at `source >= length` is refused.

Implication for the plan's risk row: the preview cannot be a 1 s offline
render on the disk thread of this CPU class. 60 s stretches take 3 to 19 s.

**Default:** the plan's fallback becomes the primary design. Preview a loop
as follows:

1. Same tempo (within 0.5 percent): play it unstretched, no render.
2. Different tempo: render only the loop's own length (loops are 2 to 20 s,
   so a 10 s loop at Rhythmic costs about 0.5 s here), on the worker thread,
   with the Rhythmic or Varispeed algorithm for the audition; cache by
   (file hash, ratio).
3. Longer files: Varispeed audition with a visible "not at session tempo,
   pitch shifts" notice, and the full-quality render only on drag into the
   session.

Cap the audition render at a bounded input length (suggest 20 s) rather than
60 s. Unmeasured: R2 engine speed (not enabled in this Rubber Band build
path), and multi-threaded channels.

## 2. Free-licensed loop packs for `plugins/content/loops.json`

Allow-list in the file: CC0-1.0, CC-BY-4.0, CC-BY-SA-4.0, own-original.
Licence is read from each OpenGameArt page's licence field (fetched with curl on
2026-11-15; WebFetch gets 403 there). Caveat for all: OpenGameArt's licence is
the uploader's claim; we cannot verify the uploader owns the material (for
example the "Pack of loopable game music" has an empty Copyright/Attribution
field). Record page URL and retrieval date in `loops.json`, and prefer the
packs below only for a default content set.

Files were downloaded and hashed here (sha256 of the file as served).
Durations from `ffprobe`.

| Pack | Licence (page field) | Files | sha256 | Notes |
|---|---|---|---|---|
| Looping Beats, https://opengameart.org/content/looping-beats (uploader `bretbernhoft`) | CC0 | `beatloops01.wav` (119.92 s, 44.1 kHz stereo), `beatloops02.wav` (119.95 s) | `1ff44d8a7c3dd80332e58d2900e1c87a1360520fe1fa222368cdffc360b1dd5f`, `7b7c9f67d842e43e78fd45b4b0d4648963fd1e22ff7b022c5a3a1ce2c04ea2ed` | Two 2-minute beat collections, not single loops: needs slicing and tempo detection. BPM not stated. |
| Bass Loop, https://opengameart.org/content/bass-loop | CC0 ("no need to credit") | `bass_loop.ogg` (21.33 s, 48 kHz stereo) | `f3f4eb475f7571d17843ce250b3d26d64f97c852057540dbe5e3f9022d7126e4` | 21.333 s equals 8 bars at 90 BPM (derived, not stated by the author). |
| Music loop variations, https://opengameart.org/content/music-loop-variations | CC0 ("public domain", "100 BPM, lossless") | `loops.zip`: 6 WAV (`level1-step1.wav` etc., 9.6 s = 4 bars at 100 BPM, one is 19.2 s) | `b155871e15cacdf8469b6030ab3b4b0b4d023bc8a115d77b099518047752c85c` | Best fit: stated tempo, loops cleanly, WAV. Game-music, not drum loops. |
| Pack of loopable game music, https://opengameart.org/content/pack-of-loopable-game-music | CC0 ("public domain") | `loops_1.zip`: 8 MP3 320 kbps, 1.9 to 10 MB each | `dc629b59d341f5af25d6c778020b25d0fb043532b95658b917492775715e5f7d` | MP3 (lossy), no tempo, no provenance text. Lowest priority. |
| Short Loops Background Music Pack, https://opengameart.org/content/short-loops-background-music-pack | CC0 | 4 OGG | not downloaded | Page shows CC0; hash not taken. |

Not acceptable, do not ship:

- Looperman, 99Sounds, producer-planet, itch.io packs (DarkcomDev, a second
  "Looping Beats"): "royalty-free" licences, not on the allow-list; some
  forbid redistribution of the raw files, which a shipped content set is.
  (Not read in full; "royalty-free" alone is not a licence we accept.)
- Freesound loops: per-file licence mix of CC0, CC-BY and CC-BY-NC; usable
  only file by file with the licence field checked and attribution stored.
  Needs an account to download; not tried.

Open questions:

- No pack found with a tempo-labelled drum loop kit in CC0; the content set
  from free sources is thin and mostly game-music. Own-original loops
  (generated by our own synth, licence `own-original`) are the dependable
  route for a drum and bass set.
- Uploader identity and original authorship are unverifiable.
- The plan's "tools check that every pack names licence, url and sha256" can
  take the hashes above verbatim.

**Default:** seed `loops.json` with "Music loop variations" and "Bass Loop"
(both CC0, WAV/OGG, tempo known or derivable) plus an own-original drum set,
slicing "Looping Beats" only if the owner wants more material. Skip MP3.
