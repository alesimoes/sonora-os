# SPDX-License-Identifier: GPL-3.0-or-later
"""One drum fit end to end: hits -> baseline -> Shape -> Timbre (+ eco) -> Verify -> outputs.

Exit codes as ADR-0046: 0 done, 1 failed (too few clean hits says so and
suggests another region), 2 usage (the CLI), 130 cancelled. A cancelled fit
keeps what it has: the network and the result are written only if they beat
the baseline, as ADR-0323 §5 says.
"""
import hashlib
import json
import os
from dataclasses import dataclass, field

import numpy as np
import torch

from sonora_train.dataset import sha256_files
from sonora_train.nam_io import export_nam as export_lstm
from sonora_train.wavio import read_wav

from . import baseline as baseline_mod
from . import eco, gen, hits as hits_mod, losses, metrics, outputs, shape_fit, timbre_fit, verify, wavenet
from .common import CLASSES, RATE
from .shape import ShapeTwin, chain_json

BUDGETS = {  # shape iterations, timbre steps, eco epochs, hard cap seconds (plan §3.4: Fast 40 min CPU)
    "fast": (80, 200, 20, 40 * 60), "best": (200, 500, 40, 100 * 60), "quick": (12, 20, 3, 300)}
IDENTITY_STEPS = {"fast": 250, "best": 400, "quick": 30}


class Refused(Exception):
    """A fit that cannot run: the message is for the operator (exit 1)."""


@dataclass
class Options:
    cls: str = "kick"
    mode: str = "isolated"
    owner_hits: str = ""
    reference_hits: str = ""
    owner_audio: str = ""
    reference_audio: str = ""
    print_audio: str = ""
    baseline: str = ""
    voice: bool = False
    budget: str = "fast"
    good_enough: bool = True
    out: str = ""
    owner_offset_s: float = 0.0
    reference_offset_s: float = 0.0
    owner_take_id: str = ""
    separators: list = field(default_factory=list)
    seed: int = 20261121
    nam_version: str = "0.5.4"
    base: str = ""
    arch: str = "feather"
    max_seconds: float = 0.0


def _wav(path, what):
    try:
        x, rate = read_wav(path)
    except (OSError, ValueError) as e:
        raise Refused(f"{what}: {e}") from e
    if rate != RATE:
        raise Refused(f"{what} is {rate} Hz, the trainer reads {RATE} Hz")
    return x


def _validate(o):
    if o.cls not in CLASSES:
        raise Refused("class must be kick or snare")
    if o.mode == "capture" and not o.print_audio:
        raise Refused("mode capture needs --print-audio (the processed print of the same hits)")
    if o.mode != "capture" and o.print_audio:
        raise Refused("--print-audio belongs to mode capture only")
    if o.mode == "mix" and o.voice:
        raise Refused("Voice is never fitted in mode mix (no f0 gate to fit to)")


def load_hits(o):
    """(owner [N, L], reference [M, L]); in capture the reference is the print cut at the owner's own onsets."""
    owner_map = hits_mod.read_hit_map(o.owner_hits)
    owner = hits_mod.cut_hits(_wav(o.owner_audio, "owner audio"), owner_map, o.cls, o.owner_offset_s)
    if len(owner) < hits_mod.MIN_CLEAN_HITS:
        raise Refused(f"too few clean hits in your track ({len(owner)}, at least {hits_mod.MIN_CLEAN_HITS}): "
                      "pick another region")
    if o.mode == "capture":
        return owner, hits_mod.cut_hits(_wav(o.print_audio, "print audio"), owner_map, o.cls, o.owner_offset_s,
                                        onsets_from=_wav(o.owner_audio, "owner audio"))
    ref = hits_mod.cut_hits(_wav(o.reference_audio, "reference audio"), hits_mod.read_hit_map(o.reference_hits),
                            o.cls, o.reference_offset_s)
    if len(ref) < hits_mod.MIN_CLEAN_HITS:
        raise Refused(f"too few clean reference hits ({len(ref)}, at least {hits_mod.MIN_CLEAN_HITS}): "
                      "pick another region of the reference")
    return owner, ref


class Fit:
    """The state one run carries between its stages."""

    def __init__(self, o, progress, cancel):
        self.o, self.progress, self.cancel = o, progress, cancel
        kind = o.budget if o.budget in BUDGETS else "fast"
        self.kind = kind
        self.it_shape, self.st_timbre, self.ep_eco, cap = BUDGETS[kind]
        self.cap = o.max_seconds or cap
        self.owner, self.ref = load_hits(o)
        self.train_idx, self.held_idx = hits_mod.split_hits(len(self.owner))
        self.held = self.held_idx or list(range(len(self.owner)))
        capture = o.mode == "capture"
        self.stats = None if capture else losses.RefStats(torch.from_numpy(self.ref).double())
        self.target = torch.from_numpy(self.ref).double() if capture else None
        self.fn = (lambda y, idx: losses.paired_loss(y, self.target[idx])) if capture else \
            (lambda y, idx: losses.unpaired_loss(y, self.stats))
        self.result = {"seed": o.seed, "class": o.cls, "mode": o.mode, "hits_used": int(len(self.owner)),
                       "hits_excluded": 0, "voice_enabled": bool(o.voice),
                       "voice": {"fitted": False, "reason": "the Voice stage is slice D4, not in this trainer"},
                       "device": "cpu", "cuda_available": bool(torch.cuda.is_available()),
                       "torch": torch.__version__, "threads": torch.get_num_threads(),
                       "hit_split": {"fit": len(self.train_idx), "held_out": len(self.held_idx)},
                       "reference_seconds": float(len(_wav(o.print_audio if capture else o.reference_audio,
                                                           "reference audio")) / RATE),
                       "verified": {"timbre": "torch", "shape": "twin"}}

    def score(self, hits):
        with torch.no_grad():
            return float(self.fn(torch.from_numpy(np.asarray(hits)).double(), torch.tensor(self.held)))

    def judge(self, got_held):
        """(feature rows, tier, esr) of held-out hits `got_held` against the reference."""
        capture = self.o.mode == "capture"
        ref = self.ref[self.held] if capture else self.ref
        esr = metrics.esr(ref, got_held) if capture else None
        rows = metrics.compare(metrics.hit_features(ref, self.o.cls), metrics.hit_features(got_held, self.o.cls),
                               self.o.cls, self.o.mode, voice=False)
        return rows, outputs.pick_tier(self.o.mode, rows, esr), esr


def stage_baseline(f):
    f.progress.start("baseline")
    f.init = baseline_mod.read_baseline(f.o.baseline) if f.o.baseline else None
    twin = ShapeTwin(values=f.init) if f.init else ShapeTwin()
    f.baseline_twin = twin
    f.baseline_out = shape_fit.shape_apply(twin, f.owner)
    f.baseline_score = f.score(f.baseline_out[f.held])
    f.result["baseline_score"] = f.baseline_score
    f.progress.emit(1, 1, scores={"baseline": f.baseline_score})


def stage_shape(f):
    o = f.o
    f.progress.start("shape")
    capture = o.mode == "capture"
    f.twin, info = shape_fit.fit_shape(
        f.owner[f.train_idx], o.mode, ref=None if capture else f.ref,
        target=f.ref[f.train_idx] if capture else None, init=f.init, iters=f.it_shape, max_seconds=f.cap * 0.4,
        progress=f.progress.callback(beats_fn=lambda l: l < f.baseline_score), cancel=f.cancel, seed=o.seed,
        good_enough=o.good_enough)
    f.shaped = shape_fit.shape_apply(f.twin, f.owner)
    f.shape_score = f.score(f.shaped[f.held])
    f.result.update(shape=info, shape_score=f.shape_score)
    n = max(1, info["iters"])
    f.progress.emit(n, n, info["best_loss"], scores={"shape_held": f.shape_score, "baseline": f.baseline_score},
                    beats_baseline=f.shape_score < f.baseline_score)


def _base_net(o, kind):
    arrays = wavenet.NANO if o.arch == "nano" else wavenet.FEATHER
    if o.base and os.path.exists(o.base):
        net, _ = wavenet.read_nam(o.base)
        return net, os.path.basename(o.base), None
    rng = np.random.default_rng(o.seed)
    sig = np.concatenate([gen.render_hits(o.cls, gen.varied_voice(o.cls, rng, 0.3), 4, seed=o.seed + i)
                          for i in range(6)])
    net = timbre_fit.new_net(arrays, o.seed)
    esr = timbre_fit.distill_identity(net, sig, steps=IDENTITY_STEPS[kind], lr=0.005, seed=o.seed)
    return net, f"identity-distilled-{o.arch}", esr


def stage_timbre(f):
    o = f.o
    f.progress.start("timbre")
    f.net, base_id, id_esr = _base_net(o, f.kind)
    info = {"stop": "cancelled", "beats_shape": False, "best_loss": f.shape_score, "history": [], "seconds": 0.0}
    if not f.cancel.requested:
        capture = o.mode == "capture"
        info = timbre_fit.fit_timbre(
            f.net, f.shaped, o.mode, ref=None if capture else f.ref, target=f.ref if capture else None,
            held=f.held_idx, steps=f.st_timbre, max_seconds=f.cap * 0.4,
            progress=f.progress.callback(beats_fn=lambda l: l < f.baseline_score), cancel=f.cancel, seed=o.seed,
            good_enough=o.good_enough)
    f.has_net = bool(info["beats_shape"])
    f.result.update(timbre=info, base_model_id=base_id, identity_esr=id_esr, has_model=f.has_net)


def stage_verify(f):
    """Judge Shape alone and Shape + Timbre through our own code where the build allows it."""
    o = f.o
    f.progress.start("verifying")
    out_dir = outputs.ensure_dir(o.out)
    binary = verify.render_binary()
    owner_held = f.owner[f.held]
    shape_held = f.shaped[f.held]
    if binary and verify.chain_supported(binary):
        shape_held = verify.chain_hits(binary, chain_json(f.twin.values()), owner_held)
        f.result["verified"]["shape"] = "cpp"
    final = shape_held
    if f.has_net:
        nam = os.path.join(out_dir, "timbre.nam")
        size = wavenet.export_nam(f.net, nam, RATE, f"Sonora drum timbre ({o.cls})", version=o.nam_version,
                                  note="Fitted by training/drumtone (ADR-0326); see the card beside it.")
        if binary:
            final = verify.kernel_hits(binary, nam, shape_held)
            f.result["verified"]["timbre"] = "cpp"
        else:
            final = timbre_fit.apply_net(f.net, shape_held)
        f.result.update(nam_bytes=size, nam_sha256=sha256_files(nam))
    f.neural_score = f.score(final)
    rows, tier, esr = f.judge(final)
    base_rows, base_tier, base_esr = f.judge(f.baseline_out[f.held])
    keep_neural = f.neural_score < f.baseline_score
    f.result.update(neural_score=f.neural_score, kept="neural" if keep_neural else "chain",
                    tier=tier if keep_neural else base_tier, features=rows if keep_neural else base_rows,
                    esr_held_out=esr if keep_neural else base_esr, baseline_tier=base_tier)
    f.progress.emit(1, 1, f.neural_score, scores={r["name"]: r["residual"] for r in f.result["features"]},
                    beats_baseline=keep_neural)
    f.final_held = final


def stage_eco(f):
    """The always-produced small variant (plan §3.1): distilled from the fitted feather."""
    idx = f.train_idx or list(range(len(f.shaped)))
    out = timbre_fit.apply_net(f.net, f.shaped[idx])
    try:
        lstm, info = eco.distill_eco(f.shaped[idx], out, epochs=f.ep_eco, seed=f.o.seed)
        path = os.path.join(f.o.out, "timbre_eco.nam")
        export_lstm(lstm, path, RATE, f"Sonora drum timbre eco ({f.o.cls})",
                    note="1x16 LSTM distilled from timbre.nam (training/drumtone).")
        f.result.update(eco_sha256=sha256_files(path), eco_val_esr=info["best_val_esr"])
    except Exception as e:   # the eco is a convenience: its failure never loses the fit
        f.result["eco_error"] = str(e)


def _stop(f):
    stops = {f.result["shape"]["stop"], f.result["timbre"]["stop"]}
    for s in ("cancelled", "budget", "good_enough"):
        if s in stops:
            return s
    return "done"


def run(o, progress, cancel):
    """Returns (exit_code, result dict). Raises Refused for exit 1."""
    _validate(o)
    torch.manual_seed(o.seed)
    f = Fit(o, progress, cancel)
    stage_baseline(f)
    stage_shape(f)
    stage_timbre(f)
    stage_verify(f)
    if f.has_net and not cancel.requested:
        stage_eco(f)
    f.result["stop"] = _stop(f)
    outputs.write_json(os.path.join(o.out, "shape.json"), outputs.shape_document(f.twin.values()))
    if f.has_net and f.result["kept"] == "neural":
        outputs.write_json(os.path.join(o.out, "timbre.card.json"),
                           outputs.card_document(f.result, o, _hashes(o, f.owner[f.held]), torch.__version__))
    f.result["files"] = sorted(os.listdir(o.out))
    outputs.write_json(os.path.join(o.out, "result.json"), f.result)
    return (130 if cancel.requested else 0), f.result


def _hashes(o, held_hits):
    """What the card's `training` block names: the config, the inputs by sha256, the held-out set."""
    cfg = json.dumps({k: v for k, v in o.__dict__.items() if k != "out"}, sort_keys=True).encode()
    ref_path = o.print_audio if o.mode == "capture" else o.reference_audio
    ds = [{"id": "owner-track-region", "sha256": sha256_files(o.owner_audio), "licence": "own", "source": "own"}]
    if o.mode != "capture":
        ds.append({"id": "reference-region", "sha256": sha256_files(ref_path), "licence": "unclear",
                   "source": "third_party"})
    return {"config": hashlib.sha256(cfg).hexdigest(), "datasets": ds, "reference": sha256_files(ref_path),
            "held_out": hashlib.sha256(np.ascontiguousarray(held_hits, dtype="<f4").tobytes()).hexdigest()}
