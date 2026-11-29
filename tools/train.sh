#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The neural-model trainer's one entry point (ADR-0321 §2, ADR-0322). Python
# and PyTorch live in training/.venv, never in CMake, the PR gate or the
# engine build. Nothing here uses sudo or touches the system Python.
#
#   tools/train.sh setup            create training/.venv, install the locked requirements (DOWNLOADS ~3 GB)
#   tools/train.sh lock             regenerate training/requirements.lock with hashes (needs network)
#   tools/train.sh render CONFIG    render the dataset with neural-render (build it first)
#   tools/train.sh fit CONFIG [--device cpu|cuda] [--epochs N]   train, export the .nam, write the report
#   tools/train.sh parity CONFIG    PyTorch vs the C++ kernel on the committed fixture
#   tools/train.sh card CONFIG      write brain/models/<id>.md from the report, print the manifest entry
#   tools/train.sh drumtone ARGS    Tone Match Drum fit (ADR-0325/0326): Shape + Timbre of a kick or snare, progress lines on stdout
#   tools/train.sh drumtone-base CLASS [--steps N]   identity-distil the base feather net of a class (training/drumtone/base)
#   tools/train.sh tonematch ARGS   Tone Match fit (ADR-0323/0324): capture, isolated stem or mix; `--job FILE` is the analyze command's form
#   tools/train.sh library ACTION   the base-model library of Tone Match: build | check
#   tools/train.sh predictor ACTION CONFIG   the tone parameter predictor (ADR-0310): data | fit | gate | register | all; needs sonora-analyze built (SONORA_ANALYZE)
#   tools/train.sh test             pytest of training/tests (CPU, quick)
#   tools/train.sh status           what is installed and which device training would use
#
# Exit 78: not set up (no virtualenv, neural-render not built); 1: a failure.
#
# Environment: NEURAL_RENDER, the path of the neural-render binary (default:
# the first one found under build*/ or .micro-build/).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TRAIN="$ROOT/training"
VENV="$TRAIN/.venv"
# pip is bootstrapped from this wheel because Debian/Ubuntu's python3 has no
# ensurepip without the python3-venv package (which needs sudo). The sha256
# is checked before anything runs.
PIP_VERSION="26.3"
PIP_URL="https://files.pythonhosted.org/packages/07/25/ee8c38ae72d66b844ce8eb9711ba905dba21ca1a8a0c960057c41cd23337/pip-26.3-py3-none-any.whl"
PIP_SHA256="f3b60b20ffaadd4415ed7957212a38ac63fa4c5fa375bd0f4a797777940fad13"

die() { echo "train.sh: $*" >&2; exit 1; }
# 78 (EX_CONFIG): nothing failed, the trainer was never set up. sonora-analyze
# tells the operator which step is missing (plugins/analyze/app/trainer_posix.h).
not_set_up() { echo "train.sh: $*" >&2; exit 78; }

venv_python() {
  [[ -x "$VENV/bin/python" ]] || not_set_up "no virtualenv: run 'tools/train.sh setup' first"
  echo "$VENV/bin/python"
}

fetch_pip_wheel() {
  local dest="$1"
  curl -fsSL --retry 3 -o "$dest" "$PIP_URL"
  echo "$PIP_SHA256  $dest" | sha256sum -c --quiet - || die "pip wheel sha256 mismatch"
}

bootstrap_venv() {
  command -v python3 >/dev/null || die "python3 not found"
  if [[ ! -x "$VENV/bin/python" ]]; then
    python3 -m venv --without-pip "$VENV"
  fi
  if ! "$VENV/bin/python" -m pip --version >/dev/null 2>&1; then
    local wheel="$TRAIN/.pip-bootstrap/pip-$PIP_VERSION-py3-none-any.whl"
    mkdir -p "$TRAIN/.pip-bootstrap"
    [[ -f "$wheel" ]] || fetch_pip_wheel "$wheel"
    PYTHONPATH="$wheel" "$VENV/bin/python" -m pip install --no-index --quiet "$wheel"
  fi
}

cmd_setup() {
  bootstrap_venv
  echo "train.sh: installing training/requirements.lock (torch is a ~0.5 GB wheel plus CUDA libraries, ~3 GB on disk)"
  "$VENV/bin/python" -m pip install --require-hashes --no-deps -r "$TRAIN/requirements.lock"
  cmd_status
}

cmd_lock() {
  bootstrap_venv
  local py; py="$(venv_python)"
  "$py" -m pip install --quiet pip-tools
  "$VENV/bin/pip-compile" --generate-hashes --allow-unsafe --strip-extras --quiet \
    --output-file "$TRAIN/requirements.lock" "$TRAIN/requirements.in"
}

cmd_status() {
  local py; py="$(venv_python)"
  "$py" -c "
import sys, torch
print('python', sys.version.split()[0], 'torch', torch.__version__)
print('device', 'cuda: ' + torch.cuda.get_device_name(0) if torch.cuda.is_available() else 'cpu')"
}

find_render() {
  if [[ -n "${NEURAL_RENDER:-}" ]]; then echo "$NEURAL_RENDER"; return; fi
  local f
  f="$(find "$ROOT"/build* "$ROOT"/.micro-build -name neural-render -type f -perm -u+x 2>/dev/null | head -1 || true)"
  [[ -n "$f" ]] || not_set_up "neural-render not built: set NEURAL_RENDER or build the target (tools/micro-build.sh)"
  echo "$f"
}

run_module() {
  local mod="$1"; shift
  local py render; py="$(venv_python)"; render="$(find_render)"
  # exec: python replaces the subshell, so a signal to the trainer reaches it.
  (cd "$TRAIN" && NEURAL_RENDER="$render" exec "$py" -m "$mod" "$@")
}

# The drum trainer runs without neural-render too (it then judges with its own twin and says so);
# with it, Timbre is verified through the C++ kernel.
run_drum_module() {
  local mod="$1"; shift
  local py render=""; py="$(venv_python)"
  if [[ -n "${NEURAL_RENDER:-}" ]]; then render="$NEURAL_RENDER"
  else render="$(find "$ROOT"/build* "$ROOT"/.micro-build -name neural-render -type f -perm -u+x 2>/dev/null | head -1 || true)"; fi
  # exec: python replaces the subshell, so a signal to the trainer reaches it.
  (cd "$TRAIN" && NEURAL_RENDER="$render" exec "$py" -m "$mod" "$@")
}

case "${1:-}" in
  setup) cmd_setup ;;
  lock) cmd_lock ;;
  status) cmd_status ;;
  render) shift; run_module sonora_train.render_cli "$@" ;;
  fit) shift; run_module sonora_train.fit "$@" ;;
  parity) shift; run_module sonora_train.parity "$@" ;;
  card) shift; run_module sonora_train.card "$@" ;;
  tonematch) shift; CUDA_VISIBLE_DEVICES="" run_module tonematch.cli "$@" ;;
  library) shift; CUDA_VISIBLE_DEVICES="" run_module tonematch.library "$@" ;;
  predictor) shift; py="$(venv_python)"; (cd "$TRAIN" && CUDA_VISIBLE_DEVICES="" exec "$py" -m predictor.cli "$@") ;;
  drumtone) shift; run_drum_module drumtone.cli "$@" ;;
  drumtone-base) shift; run_drum_module drumtone.base "$@" ;;
  test) shift; run_module pytest -q tests "$@" ;;
  *) sed -n 3,25p "${BASH_SOURCE[0]}"; exit 2 ;;
esac
