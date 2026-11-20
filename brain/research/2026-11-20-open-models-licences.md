# Open models and libraries for the neural plugins: licences, cost, C++ (2026-11-20)

## Decisão do dono (2026-11-20)

Owner: "Nada meu é comercial, então podemos usar." Weights and datasets with
non-commercial terms (CC BY-NC, CC BY-NC-SA, research-only) are allowed for the
owner's personal use. The facts verified below are unchanged; only the verdicts
in section 7 that said "not use because NC" change. Applied in the plans
`ai.neural_models` (§1.2 and risks), `ai.tone_match_drums`, `ai.vocal_glue`,
`ai.tone_match_plugin`, `ai.mix_balance`.

Rules that follow:

1. NC weights are a per-machine asset: ADR-0066 manifest entry, sha256, a model
   card in `brain/models/` that states the licence and the label
   "personal / non-commercial use". Never committed to git, never in a public
   or distributed image; the image build fetches only `cleared` weights.
2. Code with no licence at all (all rights reserved, e.g. the LarsNet repo) does
   not enter the repo, not even as a reference to copy from. It may run only as
   an external tool outside the tree if a result is needed. Its NC weights may
   be used through an ONNX export we make ourselves only if the export needs
   none of its code (otherwise: external tool).
3. UI and reports show the label "NC model" whenever an NC model took part.
4. Trigger to review: the day the owner distributes, sells, or hands the image
   to anyone else (see `ai.neural_models` risk "NC weights"), every NC asset is
   removed or replaced by a cleared one before that.
5. Updated verdicts (section 7 stays as written; read it with this table):

| Item | Was | Now (personal use) |
|---|---|---|
| Demucs / htdemucs weights | offline, user's own | real candidate, offline, ONNX Runtime in `sonora-analyze` |
| Open-Unmix `umxhq`, `umxl` | conditional / not use | real candidate (`umxl` is NC-SA: label, no redistribution) |
| LarsNet weights (CC BY-NC) | not use | candidate for drum pieces; code not usable (no licence), needs our own ONNX export path or external tool: open question |
| MERT, EnCodec weights | not use | permitted; use only if it beats a hand-built descriptor (technical recommendation unchanged) |
| MUSDB18, MedleyDB, IDMT, ENST | not use | allowed to train or evaluate personal models; result is NC-labelled |
| HPSS | baseline | stays the fallback when no model is installed |

Not changed by this decision: GPL code stays a reference only if we cannot
comply with GPL for the tree; unlicensed code stays out; no artist or brand
names; no audio leaves the machine.

Question: which open models, runtimes and datasets can ship in a GPL, possibly
commercial, distribution. Code licence and weights licence are separate columns
because they differ often.

Method. Every licence below was read from the project's own LICENSE file (GitHub
API `repos/<r>/license`), its README, the Zenodo record metadata (`/api/records/<id>`),
the Hugging Face model metadata, or the Debian `copyright` file for the package.
Nothing was downloaded except those text files; no weights fetched, nothing
trained, no audio. "NV" = not verified: could not be read from an official file
today. What a project says is not legal advice: the weights column is the
statement the authors published, not a finding about the training data.

Evidence classes: SPEC = what the licence file says; IMPL = what the project
ships or documents; MEASURED = none in this note (no inference was run).

## 0. Cross-cutting findings

1. Code MIT does not make the weights MIT. Three of the most useful models have
   weights that are NC or unclear: LarsNet (CC BY-NC 4.0), Demucs (author states
   the weights licence "is not clear"), Open-Unmix `umxl` (CC BY-NC-SA 4.0).
2. Training data is a second layer. A permissive weights licence over a model
   trained on a non-commercial corpus (MUSDB18 is `other-nc` on Zenodo) is
   weaker than it looks. ADR-0066 already has the vocabulary: manifest
   `weights_status` `cleared` or `conditional`, with `training_data_note`; a
   `conditional` model is refused unless the operator turns it on. Each model we
   ship needs its card in `brain/models/` (ADR-0066).
3. Models small enough to be shipped as ordinary files exist for amps (KB to a
   few hundred KB) and pitch (135 KB to 2 MB). Separation and embeddings are
   tens to hundreds of MB and are offline work.

## 1. Neural amp and pedal modelling (real time)

| Item | Code licence | Weights/format licence | Size | Cost | Deps | C++ without Python |
|---|---|---|---|---|---|---|
| NAM trainer (`neural-amp-modeler`) | MIT (LICENSE read) | produces `.nam`; no licence is attached to the format by the project (no spec file, no statement found; NV for any clause) | repo only | training needs a GPU box, PyTorch; offline, user side | Python, PyTorch | no (training) |
| NAM Core (`NeuralAmpModelerCore`) | MIT (read) | n/a | small | real time, WaveNet and LSTM | vendored: Eigen (MPL-2.0 per Debian packaging of Eigen: NV here), nlohmann json (MIT), xsimd (BSD-3: NV) | yes |
| NAM plugin | MIT (read) | n/a | - | - | iPlug2 | yes (a plugin, not a library for us) |
| NeuralAudio (library) | MIT (read) | reads NAM A1 and A2 WaveNet/LSTM, RTNeural keras LSTM/GRU | 886 KB repo | real time; static optimised nets for NAM A1 "Standard/Lite/Feather/Nano" and A2 "Lite/Full", LSTM 1x8..2x16; others fall back to a slower dynamic path (README) | NAM Core, RTNeural, math_approx, argparse (submodules; CREDITS.md governs terms, not read) | yes |
| RTNeural | BSD-3-Clause (read) | n/a | header-only | real time, small nets (LSTM, GRU, conv, dense); backends Eigen, xsimd or plain STL (README) | optional Eigen or xsimd | yes |
| AIDA-X | GPL-3.0 (read) | model JSON (RTNeural) from users | - | real time | RTNeural | yes; GPL code, fine for a GPL product but not copyable into a permissive one |
| NAM LV2 (community) | GPL-3.0 (LICENCE.md read) | n/a | - | - | NAM Core | yes |

`.nam` as a format: a JSON file (`version`, `architecture`, `config`, `weights`,
`metadata`). The NAM Core and the trainer are MIT and are the de facto
definition. Our reader already follows it (`plugins/native/ampcab/src/nam_file.cpp`,
its header comment says it follows NAM Core's `parse_config_json` behaviour;
code is ours, ADR-0004 clean room; `common/dsp/{include/sonora/dsp,src}/neural/`
holds the WaveNet and LSTM kernels, ADR-0111). Two gaps worth recording:

- The reader accepts versions 0.5.x and 0.6.x and architectures WaveNet and
  LSTM only. NeuralAudio's README says the upstream trainer now also has an
  "A2" WaveNet family (A2 "Lite" and "Full"), and NAM Core ships
  `example_models/A2.nam` (665,758 bytes) plus `slimmable_*` examples. Whether
  A2 files carry a new `version` or `architecture` string was not read; open
  question for a follow-up (read the Core's `get_dsp.cpp` and a header of
  `A2.nam`).
- Captured models (a user's own amp captures, or community downloads) carry
  their own licence from whoever made them. The community sites' terms were not
  read (NV). Rule for us: ship no third-party captures in the image; the user
  loads their own.
- The trainer's standard input signal licence: NV (not found in the README).

## 2. Source separation (voice, drums, bass, other)

| Item | Code licence | Weights licence | Size | Cost | C++ without Python |
|---|---|---|---|---|---|
| Demucs (`facebookresearch/demucs`, archived 2024-04; fork `adefossez/demucs` MIT, active) | MIT (read) | README, section License: "The license of the weights is not clear: MusDB contains some data that were only usable for research purpose... cannot help granting a license"; the 6-source variant was trained on the vendor's internal data "which likely means CC-NC-BY"; v4 trained on MUSDB HQ plus 800 extra songs | v4 hybrid-transformer checkpoints about 84 MB each (Content-Length of the official download URLs; which URL is which name was not checked) | offline: heavy on CPU (not measured here) | no in the repo (PyTorch); community ports exist, NV |
| Open-Unmix `umxhq` | MIT (read) | Zenodo 3370489 says `mit-license`, trained on MUSDB18-HQ, whose Zenodo record 3338373 is `other-nc`: conditional | 4 targets x 35.6 MB (Zenodo file sizes) | much lighter than Demucs; offline or near real time on CPU, NV | no (PyTorch; ONNX export possible, NV) |
| Open-Unmix `umxl` | MIT | CC BY-NC-SA 4.0 (README says so; Zenodo 5069601 same) | 4 x 113 MB | as above | no |
| Spleeter | MIT (read) | README states only "code is MIT"; no weights statement found: unknown | `4stems.tar.gz` 146 MB (GitHub release asset size) | light, TensorFlow | no |
| LarsNet (drums: kick, snare, toms, hi-hat, cymbals) | no LICENSE file in the repo (GitHub reports none); README does not state a code licence either: treat as all rights reserved until read | README: pretrained checkpoints "licensed under CC BY-NC 4.0" (562 MB zip, Google Drive link). Non-commercial: not usable | 562 MB | faster than real time per its README | no (PyTorch) |
| StemGMD (LarsNet's training set) | - | dataset CC BY 4.0 (Zenodo 7860223 `cc-by-4.0`; 186.8 GB), but its README says the audio is MIDI rendered with a commercial DAW's bundled drum-kit instrument: the sample rights of that instrument are not settled by the dataset licence (NV) | 186.8 GB | - | - |

Conclusions for `ai.tone_match_drums` (its plan: "LarsNet weights believed CC BY-NC -> not in image;
researcher verifies"): verified. The official README says CC BY-NC 4.0 for
the weights; the repo has no code licence file. Do not ship, do not make a
manifest entry `cleared`. If a drum-level separator is ever wanted it must
be trained by us (or by the user) on cleared data (section 6); the architecture
is described in a published paper, but its code has no stated licence, so
reimplement from the paper, not from the repo.

No open drum-piece separator with cleared weights was found in this pass. Not
searched exhaustively (open question, see gaps).

## 3. Pitch and note estimation

| Item | Code | Weights | Size | Cost | C++ without Python |
|---|---|---|---|---|---|
| CREPE (`marl/crepe`) | MIT (read) | no separate statement in README or tree (weights are fetched by the package); likely MIT, NV | the repo tree has no weight file; the converted `torchcrepe` has `tiny.pth` 1.96 MB and `full.pth` 89 MB | `tiny` is cheap; `full` is a heavy CNN, offline or light real time, not measured | no (TF/PyTorch); ONNX export possible, NV |
| torchcrepe | MIT (read) | "converted from the tiny and full models" (README) | as above | as above | no |
| SwiftF0 | MIT (read) | `model.onnx` in the repo, 135,090 bytes, under the repo's MIT licence | 135 KB | tiny, designed for CPU (see README) | runtime is ONNX Runtime only (README: hard deps numpy + onnxruntime); the model is a plain ONNX file, so C++ ORT can run it |
| basic-pitch (notes, polyphonic) | Apache-2.0 (read) | ships in the repo: `nmp.onnx` 230,444 bytes, TFLite, CoreML, TF; same Apache-2.0 licence (README line "licensed under the Apache License"); training data not stated here | 230 KB | tiny | ONNX or TFLite from C++: yes; pre/post-processing (CQT, note decoding) is Python and would be reimplemented |
| PENN | MIT (read) | NV | NV | - | no |
| FCPE | MIT (read) | NV | NV | - | no |
| RMVPE | `Dream-High/RMVPE` Apache-2.0 (read); `yxlllc/RMVPE` has no licence file (read: none) | NV (README has no mention) | NV | - | no |
| SPICE | model card on Kaggle models (page fetched; licence line not found by text search: NV) | NV | NV | - | TFLite model; NV |
| PESTO | LGPL-3.0 (read) | NV | NV | - | no |
| pYIN | `c4dm/pyin` Vamp plugin GPL-2.0 (read); `librosa` implementation ISC (read); `sevagh/pitch-detection` C++ MIT (read), includes YIN, pYIN, MPM | n/a, classical | none | classical DSP, real time on CPU | yes (`sevagh/pitch-detection` is C++) |
| aubio (YIN etc.) | GPL-3.0 (read) | n/a | - | real time | yes (C) |
| Essentia | AGPL-3.0 (read) | its model zoo licences: NV | - | - | yes, but AGPL |

Implementation note: what we already have is classical. ADR-0066 keeps the
classical path as default and a model as opt-in. A classical pitch tracker
(YIN/pYIN/MPM) covers mono instruments in real time with no weights at all.

## 4. Audio embeddings for tone and timbre comparison

| Item | Code | Weights | Notes |
|---|---|---|---|
| CLAP, LAION (`LAION-AI/CLAP`) | CC0-1.0 (read) | HF `lukewys/laion_clap` `cc0-1.0`; `laion/clap-htsat-unfused`, `laion/larger_clap_music`, `laion/larger_clap_general` `apache-2.0` (HF metadata) | text-audio joint embedding; sizes NV; training sets include many scraped audio corpora (data caveat); transformer, offline |
| CLAP, MS (`microsoft/CLAP`, archived) | MIT (read) | HF `microsoft/msclap` licence `ms-pl`; Zenodo 8378278 `cc-by-3.0-us` (two statements, both permissive, differ) | NV sizes |
| MERT | NV (HF repo, no code licence read) | HF `m-a-p/MERT-v1-95M` and `-330M`: `cc-by-nc-4.0` (metadata) | non-commercial: do not use |
| EnCodec | MIT (README: "code in this repository is released under the MIT license") | not stated in the current README; HF `facebook/encodec_24khz` card has no licence field. I recall CC BY-NC for the weights from an earlier README, not verifiable here: NV, treat as NC | NV |
| DAC (`descript-audio-codec`) | MIT (read) | "Weights are released as part of this repo under MIT license" (README) | release asset `weights_44khz_16kbps.pth` 257 MB; heavy |
| VGGish | repo `tensorflow/models` Apache-2.0 (read) | checkpoint at `storage.googleapis.com/audioset/vggish_model.ckpt`; the README read has no weights licence line: NV | small CNN, 128-d embedding; speech/AudioSet-trained, coarse for guitar tone |
| OpenL3 | MIT (read) | README "Model Weights License": CC BY 4.0 | audio embeddings, usable commercially with attribution; trained on AudioSet-derived video audio (data caveat) |
| PANNs (`audioset_tagging_cnn`) | MIT (read) | Zenodo 3987831 `cc-by-4.0` | CNN14 etc.; trained on AudioSet |

For the tone-match plugin (`ai.tone_match_plugin`) the sound case is: a
learned embedding is not needed to compare two tones. A hand-built
descriptor (third-octave curve, THD/harmonic profile, dynamics) is
auditable and has no licence. Learned embeddings (DAC encoder, OpenL3, PANNs,
CLAP-music) are candidates only as an optional offline scorer on the user's side.

## 5. C++ inference runtimes

| Runtime | Licence | Size | Real time without allocation | Debian trixie (our image: `iso/auto/config` `--distribution trixie`) |
|---|---|---|---|---|
| ONNX Runtime | MIT. Upstream LICENSE could not be fetched today (GitHub API 404 for the repo path); read instead from the Debian source package's `debian/copyright` for 1.21.0 (a Debian `copyright` lists Expat for most files, with BSD and Apache-2.0 and MPL-2.0 components; model files, `.onnx` and `.bin`, are excluded from the source for unclear licences) | large (tens of MB shared library) | no guarantee in documentation read; `Run()` is not documented as allocation-free: measure before using on the audio thread. Offline analysis is fine | yes: `libonnxruntime1.21`, `libonnxruntime-dev` (trixie), 1.23.2 in sid |
| RTNeural | BSD-3-Clause | header-only | designed for real time (README) | not in Debian (sources.debian.org 404); vendor it (ADR-0008 style) |
| libtorch (PyTorch) | BSD-style with a NOTICE file (LICENSE read, GitHub shows no SPDX) | very large | no | `pytorch` source package 2.6.0 in trixie; too big for the image |
| TensorFlow / TFLite (now LiteRT) | Apache-2.0 (both read) | TFLite small, TF huge | TFLite interpreters allocate tensors at init, then invoke: standard design, not verified here | no `tensorflow-lite` source package in Debian (404) |
| ggml | MIT (read) | small static lib | CPU kernels; allocation behaviour NV | only `ggml` 1.0.0 in experimental |
| ncnn | BSD-3-Clause (LICENSE.txt read, with listed third-party exceptions) | small | NV | not in Debian (404) |
| Eigen, xsimd (for our own kernels) | Eigen MPL-2.0 (NV file read), xsimd BSD-3 (NV) | header-only | yes | `eigen3` 3.4.0 and `xsimd` 13.2.0 in trixie |

Recommendation: keep audio-thread nets in our own kernels
(`common/dsp/neural`, ADR-0111) or RTNeural-class code; use ONNX Runtime only
off the audio thread, as ADR-0066 already does (`SONORA_WITH_ONNX`).

## 6. Datasets that can train amp, guitar, drum and voice models

Licence read from Zenodo record metadata unless said. CC BY 4.0 allows
commercial use with attribution; NC and ND do not fit.

| Dataset | Licence | Content | Use |
|---|---|---|---|
| GuitarSet (Zenodo 3371780) | CC BY 4.0 | acoustic guitar, hexaphonic plus mic, 8.2 GB | pitch/transcription; not electric amp |
| Guitar-TECHS (Zenodo 14963133) | CC BY 4.0 | electric guitar, DI, amp mic, MIDI, 4.1 GB, three players | best found for DI-to-amp pairs and tone matching; verify each player's consent text (NV) |
| EGDB rendered by a commercial amp simulator (Zenodo 12674910) | CC BY 4.0 | DI plus rendered wet, 240 tracks, 1.0 GB | rendered by a commercial plugin: its licence on the output is not covered by the dataset licence (NV); do not train a shipped amp model on it |
| Five guitar dataset (Zenodo 4988354) | CC BY 4.0 | 0.7 GB | NV content |
| EGSet12 (Zenodo 11406378) | CC BY 4.0 | 12 solo electric guitar performances, 0.1 GB | small |
| IDMT-SMT-Guitar / Bass / Chords / Drums (Zenodo 7544110, 7188892, 7544213, 7544164) | CC BY-NC-ND 4.0 | - | not usable |
| E-GMD (Zenodo 7831072 16 kHz copy; Magenta page says CC BY 4.0) | CC BY 4.0 | electronic drum kit audio of GMD MIDI, 444 h by the page | usable; mixed output, no per-drum stems; sounds are the e-kit's own samples (NV on their terms) |
| StemGMD | CC BY 4.0 | per-drum stems, 1224 h | the dataset licence is open, the sample rights of the rendering instrument are not documented here: conditional |
| Slakh2100 (Zenodo 4599666) | CC BY 4.0 | synthesised multitrack from MIDI, 104 GB | stems for separation; synthetic timbre |
| VocalSet (Zenodo 1442513) | CC BY 4.0 | solo singing, 8.1 GB | voice |
| MUSDB18-HQ (Zenodo 3338373) | `other-nc` | 22.7 GB | non-commercial; do not train a shipped model on it |
| ENST-Drums (Zenodo 21506051 / 1415902) | CC BY-NC-ND 4.0 / `other-nc` | drums | not usable |
| MedleyDB (Zenodo 1715175 / sample 1438309) | restricted (full) / CC BY-SA 4.0 (sample only) | multitrack | not usable (full) |
| VCTK (Edinburgh DataShare) | page says a Creative Commons licence; which one was not read | speech | NV |
| Common Voice | licence statement not confirmed from the page fetched | speech | NV |
| Community amp captures and DI libraries | per uploader | - | not usable by default; terms NV |

What is not viable: training a shipped model on any NC or ND dataset (MUSDB18,
IDMT, ENST, MedleyDB), on third-party commercial recordings, or on audio
rendered with a vendor's sample library whose output terms are unread.
What is viable: record our own DI and reamp pairs with the hardware in
hand (rights are then ours), plus the CC BY sets above with attribution kept in
the model card.

## 7. Recommendation

| Item | Verdict | Why |
|---|---|---|
| Our own NAM kernels + `.nam` reader (ADR-0111), NeuralAudio-class fallback | use | MIT sources, no weights ship; user supplies captures |
| RTNeural (keras LSTM/GRU/conv) | use (vendored) | BSD-3, header-only, real time |
| NAM Core | use as reference only | MIT; we already have our own kernels |
| AIDA-X, NAM LV2 | only as references | GPL-3; copy nothing into a possibly commercial tree |
| Demucs weights | only offline, user's own download | weights licence unclear per its author |
| Demucs code | use only as a reference | MIT |
| Open-Unmix `umxhq` weights | only offline, user's own | MIT on Zenodo but trained on an NC dataset |
| Open-Unmix `umxl`, LarsNet weights, MERT, EnCodec weights (NV) | not use | NC or unstated |
| Spleeter weights | not use in image; user's own | weights licence unstated |
| LarsNet code | not use | no licence file |
| basic-pitch (`nmp.onnx`) | use as optional offline pass | Apache-2.0, 230 KB |
| SwiftF0 | use as optional model | MIT, 135 KB, ONNX |
| CREPE tiny | candidate | MIT code; weights statement NV |
| YIN/pYIN/MPM (classical) | use | no weights; `sevagh/pitch-detection` MIT in C++ |
| aubio, c4dm pyin, Essentia, PESTO | not use in a possibly commercial image | GPL, AGPL, LGPL |
| DAC (MIT weights), OpenL3 (CC BY), PANNs (CC BY), CLAP LAION (CC0/Apache) | optional offline scoring | permissive, but heavy and AudioSet-style training data |
| VGGish | not use | weights statement NV; coarse |
| ONNX Runtime | use, off the audio thread, only in `sonora-analyze` | MIT, in Debian trixie, ADR-0066 |
| libtorch, TF full | not use | size |
| TFLite/LiteRT, ggml, ncnn | not use now | not needed; reconsider with a concrete model |
| Datasets: Guitar-TECHS, GuitarSet, E-GMD, Slakh, VocalSet | use with attribution | CC BY 4.0 |
| Datasets: MUSDB18, IDMT, ENST, MedleyDB, rendered-by-plugin sets | not use | NC/ND or unclear output rights |

## 8. Gaps and open questions

- Upstream `microsoft/onnxruntime` LICENSE not read (API 404); only Debian's `copyright` file.
- NAM A2: version/architecture strings and file layout not read; our reader rejects what it does not know.
- `.nam` format licence statement, trainer standard-input-signal licence, community capture terms: not found.
- CREPE, PENN, FCPE, RMVPE, SPICE, PESTO, VGGish, EnCodec weights licences: not read (NV).
- LarsNet has no code licence file; Spleeter has no weights statement. We did not contact the maintainers.
- Demucs weights: no way to settle without the authors; the author's own text is quoted above.
- Drum-piece separation with cleared weights: no candidate found; search was not exhaustive.
- No inference cost was measured (no model run). Every "heavy/light" is the file size and the project's own text, not a timing. Needs a measurement on named hardware before any budget (ADR-0011 class E) is set.
- Vocal and speech sets VCTK, Common Voice: licence not confirmed.
- Training-data legality of AudioSet-derived weights (OpenL3, PANNs, CLAP, VGGish) is not settled by their weights licences.

## Sources

GitHub licence endpoints and READMEs: sdatkinson/neural-amp-modeler, NeuralAmpModelerCore, NeuralAmpModelerPlugin, mikeoliphant/NeuralAudio, mikeoliphant/neural-amp-modeler-lv2, AidaDSP/AIDA-X, jatinchowdhury18/RTNeural, facebookresearch/demucs, adefossez/demucs, sigsep/open-unmix-pytorch, deezer/spleeter, polimi-ispl/larsnet, marl/crepe, maxrmorrison/torchcrepe, spotify/basic-pitch, lars76/swift-f0, interactiveaudiolab/penn, CNChTu/FCPE, Dream-High/RMVPE, yxlllc/RMVPE, SonyCSLParis/pesto, aubio/aubio, c4dm/pyin, librosa/librosa, MTG/essentia, sevagh/pitch-detection, LAION-AI/CLAP, microsoft/CLAP, facebookresearch/encodec, descriptinc/descript-audio-codec, tensorflow/models (research/audioset/vggish), marl/openl3, qiuqiangkong/audioset_tagging_cnn, ggml-org/ggml, pytorch/pytorch, tensorflow/tensorflow, google-ai-edge/LiteRT, Tencent/ncnn.
Zenodo `https://zenodo.org/api/records/<id>`: 3370489, 5069601, 7860223, 3987831, 8378278, 3338373, 14963133, 12674910, 3371780, 7831072, 4599666, 1442513, 7544110, 7544164, 21506051, 1715175.
Hugging Face `https://huggingface.co/api/models/<id>`: m-a-p/MERT-v1-95M, m-a-p/MERT-v1-330M, laion/*, lukewys/laion_clap, microsoft/msclap, facebook/encodec_24khz.
Debian: `https://sources.debian.org/api/src/<pkg>/` and onnxruntime 1.21.0 `debian/copyright`, `debian/control`.
Magenta E-GMD page: https://magenta.tensorflow.org/datasets/e-gmd
In-tree: `plugins/native/ampcab/src/nam_file.cpp`, ADR-0111, ADR-0066, `planning/plans/ai.tone_match_drums.md`, `planning/plans/ai.tone_match_plugin.md`.
