# training/: the neural-model trainer (ADR-0321, ADR-0322)

Python and PyTorch, run only through `tools/train.sh`. It is not in CMake,
not in the PR gate and not in the engine build. Nothing here touches the
system Python or needs `sudo`.

## Setup (explicit, downloads about 3 GB)

    tools/train.sh setup      # training/.venv, from training/requirements.lock (sha256 pinned)
    tools/train.sh status     # python, torch, and the device training would use

`setup` bootstraps pip from a wheel pinned by sha256 (Ubuntu's `python3` has
no `ensurepip` without the `python3-venv` package) and installs the lock with
`pip install --require-hashes --no-deps`. torch is a 0.5 GB wheel plus the
CUDA libraries it depends on. To change a requirement, edit
`requirements.in` and run `tools/train.sh lock`.

Training uses CUDA when `torch.cuda.is_available()`, else the CPU
(`--device cpu|cuda|auto`). A 1x16 LSTM is far too small for a GPU to pay.

## Use

    tools/train.sh fit configs/tube_drive.json      # render, train, export, judge, report
    tools/train.sh render configs/tube_drive.json   # only the dataset
    tools/train.sh parity configs/tube_drive.json   # PyTorch vs the C++ kernel on the fixture
    tools/train.sh test                             # pytest (CPU); needs neural-render built

`neural-render` (`plugins/native/tools/neural-render`) is built through
CMake (`tools/micro-build.sh`); set `NEURAL_RENDER` to its path or let
`tools/train.sh` find it under `build*/`.

## What is where

| Path | What |
|---|---|
| `signals/*.json` | the dataset's signal list: seeded sweeps, noise, level ramps, plucked strings, rendered through our own processor at fixed settings. No third-party audio |
| `configs/*.json` | one model: job, seed, architecture, hyper-parameters, export path |
| `sonora_train/` | `model` (LSTM as the kernel runs it), `nam_io` (the `.nam` writer), `trainer`, `losses`, `dataset`, `parity`, `fit` |
| `tests/` | pytest: loss, WAV, a short real training run, weight layout, export parity against the C++ kernel |
| `tests/fixtures/` | the parity fixture, at most 256 KB |
| `out/` | datasets, reports and scratch `.nam` files: ignored by git |

## Reproducible means

The same data hashes, config and seed give a model that passes the same
gates (ADR-0321 §7). Not the same bits: PyTorch's CPU kernels and thread
count change the last digits. The shipped `.nam` is pinned by its sha256 on
its card and is never retrained by CI. The report (`out/<name>/report.json`)
holds what the card's `training` block needs: the config and dataset hashes,
the seed, the framework, the test ESR through the C++ kernel, and the time.

## Rules

Weights in git are at most 2 MB per file; datasets are never committed (the
generator and its signal list are, and the card records their sha256).
Non-commercial data or weights stay out of git and out of any image that is
distributed (ADR-0321 §5).
