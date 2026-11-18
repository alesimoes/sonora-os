# Stem separation ML backend (logic.stem_split.rest)

Date 2026-11-15. Desk research only: nothing here was run on our hardware.
Every timing below is a third party's, on their machine. Primary sources are
cited; community model cards are marked as such.

## The interface to fill

`common/stems/include/sonora/stems/stem_separator.h` (ADR-0165): offline, worker
thread, `separate(StemRequest, StemResult&, ProgressSink*, std::string* err)`,
cancel by `report()` returning false, `supports(StemKind)` per kind
(Vocals, Drums, Bass, Other, Harmonic, Percussive). Float planar in, channel-major
out. Existing separators (`separators.h`): `hpss`, `centre`, listed by
`default_separators()`. A model backend is a third `StemSeparator` returning
Vocals/Drums/Bass/Other (4-source) and adding it to `default_separators()` only
when its weights file is present. The model works at 44.1 kHz stereo; resampling
and mono-to-stereo belong in the adapter, not in the interface.

## Candidates

| Candidate | Code licence | Weights licence | Quality (MUSDB18) | Runtime without Python |
|---|---|---|---|---|
| HTDemucs / htdemucs_ft (Meta) | MIT ([README s. License](https://github.com/facebookresearch/demucs)) | UNRESOLVED, see below | htdemucs_ft 9.00 dB SDR (README); 4-source trained on MUSDB-HQ + 800 extra songs | demucs.cpp (Eigen), ONNX exports |
| Open-Unmix `umxhq` / `umx` | MIT ([repo](https://github.com/sigsep/open-unmix-pytorch)) | `umxhq` Zenodo record lists MIT ([zenodo 3370489](https://zenodo.org/records/3370489)); trained on MUSDB18-HQ | median SDR vocals 6.25, bass 5.07, drums 6.04, other 4.28 (repo table) | PyTorch only; ONNX export possible, not verified |
| Open-Unmix `umxl` | MIT | CC BY-NC-SA 4.0, non-commercial (repo README) | 7.21/6.02/7.15/4.89 | rejected on licence |
| Spleeter (Deezer) | MIT (repo README) | repo page states none; not verified | no figures on the page | TensorFlow; not checked further |

### The weights question (blocking for HTDemucs)

- The Demucs repo is MIT and was archived read-only on 2025-01-01; only a fork
  (adefossez/demucs) takes important fixes (repo README, GitHub banner).
- The README states a licence for the code only. It does not state one for the
  pretrained weights.
- The HF repo `adefossez/HTDemucs` carries an MIT tag, and users have asked
  repeatedly whether that is deliberate; no maintainer reply on the page
  ([discussion 1](https://huggingface.co/adefossez/HTDemucs/discussions/1)).
  That thread also cites older Demucs issues saying the weights were
  "provided for research purpose" (the thread's own claim, not verified by us).
- Third-party ports disagree: some say MIT, some CC BY-NC (community model cards,
  via search; not authoritative).
- Training data includes MUSDB18-HQ plus 800 extra songs (README); we did not
  establish the terms of either.

Conclusion: we cannot call HTDemucs weights "free licence" on the evidence found.
Shipping them in the image, or downloading them, needs a written statement from
the maintainers or the owner accepting the risk. Not decidable by research.

### Open-Unmix `umxhq`: the only clearly free option found

Code MIT, weights record MIT on Zenodo. Caveat: trained on MUSDB18-HQ, whose own
licence we did not check (open question). Quality is about 3 dB SDR below
htdemucs_ft on vocals/drums (different metrics and test conditions: UMX numbers
are median-of-medians from the repo table, Demucs 9.00 is the README's overall
figure; not strictly comparable).

## Runtimes

| Runtime | Licence | Debian | Notes |
|---|---|---|---|
| demucs.cpp | MIT ([repo](https://github.com/sevagh/demucs.cpp)) | not packaged (not checked in the archive) | C++17 + header-only Eigen; optional OpenBLAS/OpenMP; library has no threads except via BLAS; own ggml-format weights, f16 sizes: htdemucs 4s about 81 MB, 6s about 53 MB, ft models about 81 MB each (README). Runs HTDemucs and hdemucs_mmi only, not Open-Unmix. |
| ONNX Runtime | MIT (upstream; not re-verified here) | `onnxruntime` source package builds `libonnxruntime-dev`, `libonnxruntime1.x`, `libonnxruntime-providers`; Debian Deep Learning Team; tracker shows 1.23.2+dfsg in testing, 1.27.1+dfsg-1 newest upload ([tracker](https://tracker.debian.org/pkg/src:onnxruntime)) | Runs any exported model, so it covers both HTDemucs ONNX exports and a UMX export. Unverified: which Debian release our image tracks carries it. |
| libtorch | BSD-style (not re-verified) | no Debian package found in this research | very large; rejected for the image on size, not measured. |
| ggml proper | MIT | not packaged | demucs.cpp uses only the ggml file format, not the ggml library (README). |

## CPU speed for a 4-minute song

Only third-party numbers exist. None is ours.

- demucs.cpp author, AMD Ryzen 5950X (16c/32t), 4-minute song, htdemucs 4-source:
  single-process 10m23s wall (29m42s user CPU); 4 threads x 4 OpenMP 4m9s wall;
  Demucs v3 (hdemucs_mmi) with the mt variant 2m35s
  ([PERFORMANCE.md](https://github.com/sevagh/demucs.cpp/blob/main/.github/PERFORMANCE.md)).
  The library trades speed for low memory against PyTorch; that is slower than
  real time on 16 cores in single-process mode.
- Demucs README: roughly 1.5x track duration on its reference setup (CPU/GPU not
  stated on the page); htdemucs_ft about 4x slower than htdemucs.
- Community ONNX cards (Apple M4 Pro, self-reported, not independent): about
  0.2 real-time factor for fp32 htdemucs, i.e. about 50 s for 4 min
  ([example card](https://huggingface.co/StemSplitio/htdemucs-onnx) is one of several;
  numbers not reproduced by us). x86 may differ a lot.

Reading: ONNX Runtime is plausibly several times faster than demucs.cpp on the
same CPU, but the claim rests on mixed hardware and is unverified.

## Quality

demucs.cpp reports one MUSDB18-HQ test track (Zeno - Signs): C++ output within
about 0.1 dB SDR of PyTorch for 4-source ([SDR_scores.md](https://github.com/sevagh/demucs.cpp/blob/main/.github/SDR_scores.md)).
One track is anecdotal. The 6-source model's "other" stem scores about 0.17 dB on
that track, so 6-source is not worth shipping.

## Recommendation

Default: build the backend as `OnnxSeparator : StemSeparator` over ONNX Runtime
(C API or C++ header from `libonnxruntime-dev`), behind a CMake option
`SONORA_STEMS_ONNX` that is OFF by default and loads the model from a path at
runtime, so no weights are in the repo or the ISO. Reasons: one Debian-packaged,
MIT runtime that runs whichever model we are allowed to ship; swapping models
is a file change; works with no Python.

Model choice, in order:
1. Open-Unmix `umxhq` (MIT code, MIT weights record) is the only model whose
   weights licence is clearly free on the evidence; quality is moderate.
   An ONNX export must be produced offline (needs Python once, at build time,
   not at runtime) and its STFT/iSTFT done in our C++ because ONNX export of
   those ops is fragile (unverified).
2. HTDemucs (4-source) as an opt-in, user-supplied weights file, until the
   weights licence is clarified in writing. The runtime path is identical.

Do not ship `umxl`, htdemucs_ft bags, or the 6-source model.

Fallback if ONNX Runtime is unacceptable: demucs.cpp (MIT, Eigen only, small
dependency set) for HTDemucs only; slower, same weights-licence problem.

Needs an ADR before code (architecture decision: new third-party dependency,
default OFF), reserved by the coordinator.

## Open questions

1. Licence of the HTDemucs weights; ask the maintainer (adefossez fork) or the
   owner decides. Same for MUSDB18-HQ terms as training data of `umxhq`.
2. Measured speed on our reference CPU for a 4-minute stereo file for ONNX
   Runtime with htdemucs and with umxhq; none done here.
3. ONNX Runtime version in the Debian release the image uses, and its installed
   size (mirror pages quoted 83 kB / 559 kB for the dev package only, old
   version; the runtime library itself was not measured).
4. Whether a Open-Unmix ONNX export with STFT outside the graph reproduces the
   published SDR.
5. Spleeter weights licence and training data (page states neither).
6. Peak memory for a 4-minute file under ONNX Runtime and demucs.cpp.
