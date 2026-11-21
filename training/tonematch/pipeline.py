# SPDX-License-Identifier: GPL-3.0-or-later
"""The two fits end to end (ADR-0324 section 2): baseline, base model, warm start, fit, verify, keep.

    run_isolated(job)   isolated stem or mix: unpaired fine-tune, never worse than the baseline
    run_capture(job)    DI + wet of one performance: paired training, the only "exact"

`job` is cli.Job (arrays already read, cut to the region and normalised in
rate). The result is an `Outcome`; report.py turns it into the report and
the card, and the asset is stored in the session only when the network is
kept (a cancelled fit that does not beat the baseline leaves the session
untouched).
"""
import copy
import os
import tempfile

import torch

from sonora_train.model import NamLstm
from sonora_train.nam_io import export_nam

from . import assets, eco, features as F, gates, library, paired, report, unpaired, verify, warm_start
from .progress import Progress
from .runner import model_output


class Outcome:
    def __init__(self):
        self.kept = "chain"
        self.stop = "done"
        self.tier = "not_reached"
        self.baseline_score = float("inf")
        self.neural_score = float("inf")
        self.kept_res = {}
        self.scores = {}
        self.sha = ""
        self.size = 0
        self.eco_sha = ""
        self.eco_esr = None
        self.arch = "lstm-1x16"
        self.base_id = ""
        self.base_sha256 = ""
        self.extra = {}


def _store(job, outcome, model, rate, workdir, name_stub):
    """Writes the kept model (and its eco variant) into the session; fills sha, size and the eco sha."""
    nam = os.path.join(workdir, name_stub + ".final.nam")
    export_nam(model, nam, rate, "Tone Match model", version=job.nam_version,
               training={"pipeline": "training/tonematch", "mode": job.mode, "seed": job.seed})
    outcome.size = os.path.getsize(nam)
    outcome.sha, _ = assets.store_model(job.session, nam)
    if job.eco_epochs > 0:
        eco_model, outcome.eco_esr = eco.distill_eco(model, job.di, rate, job.eco_epochs, seed=job.seed)
        eco_path = os.path.join(workdir, name_stub + ".eco.nam")
        export_nam(eco_model, eco_path, rate, "Tone Match model (eco)", version=job.nam_version)
        outcome.eco_sha, _ = assets.store_model(job.session, eco_path)


def _finish(job, outcome, model, neural, baseline, rate, workdir):
    """Applies the never-worse rule, the tier, and stores the asset when the network is kept."""
    outcome.neural_score, outcome.baseline_score = neural[0], baseline[0]
    outcome.kept = verify.choose(neural[0], baseline[0])
    kept = neural if outcome.kept == "neural" else baseline
    outcome.kept_res = kept[1]
    outcome.tier = gates.tier_reached(kept[1], job.mode)
    outcome.scores = {k: v for k, v in kept[1].items() if v is not None}
    outcome.scores["neural_score"] = outcome.neural_score
    if outcome.kept == "neural":
        _store(job, outcome, model, rate, workdir, "tonematch")
        assets.store_card(job.session, outcome.sha, report.build_card(job, outcome))
    return outcome


def _begin(job):
    progress = Progress(job.out, job.control)
    progress.emit("baseline", 0, 1)
    return progress


def run_isolated(job):
    rate = job.rate
    progress = _begin(job)
    outcome = Outcome()
    ref = job.ref
    ref_hi = F.extract(ref, rate, 8192)
    members = library.load_library(job.library_dir)
    member, base_model, base_scores = library.pick_base(members, job.di, ref_hi, rate, job.mode)
    outcome.base_id, outcome.base_sha256 = member["id"], member["sha256"]
    base_out = model_output(base_model, job.di, rate)
    teacher = job.teacher if job.teacher is not None else base_out
    with tempfile.TemporaryDirectory() as workdir:
        # The baseline is scored the way the network will be: its signal against the reference.
        baseline = verify.baseline_signal_score(ref_hi, teacher, rate, job.mode)
        progress.emit("baseline", 1, 1, scores=gates.live_scores(baseline[1]))
        model = copy.deepcopy(base_model)
        steps = warm_start.warm_start(model, job.di, teacher, job.cfg, job.control, progress, job.seed)
        progress.emit("warm_start", steps, job.cfg["warm_steps"])
        fit = unpaired.finetune(model, job.di, teacher, ref, rate, job.cfg, job.mode, job.control, progress,
                                baseline[0], job.good_enough, job.seed)
        outcome.stop = fit.stop
        progress.emit("verifying", 0, 1)
        out_torch = model_output(model, job.di, rate)
        matched, gain = verify.level_matched(model, ref, out_torch, rate)
        sc, res, _, diff, _ = verify.kernel_score(job.render_bin, matched, job.di, ref_hi, rate, job.mode, workdir,
                                                   "candidate", job.nam_version)
        outcome.extra = {"base_scores": base_scores, "warm_steps": steps, "fit_steps": fit.steps_run,
                         "best_step": fit.best_step, "history": fit.history, "level_gain": gain,
                         "parity_max_abs_diff": diff, "torch_best_score": fit.best_score}
        _finish(job, outcome, matched, (sc, res), baseline, rate, workdir)
        progress.emit("verifying", 1, 1, scores=gates.live_scores(outcome.kept_res),
                      beats_baseline=outcome.kept == "neural")
    return outcome


def run_capture(job):
    rate = job.rate
    progress = _begin(job)
    outcome = Outcome()
    dry, wet, lag = paired.align(job.di.numpy(), job.wet.numpy(), rate)
    dry, wet = torch.from_numpy(dry.copy()), torch.from_numpy(wet.copy())
    (tx, ty), (vx, vy) = paired.split_held_out(dry, wet, job.cfg["train_fraction"])
    wet_hi = F.extract(vy, rate, 8192)
    members = library.load_library(job.library_dir)
    member, base_model, base_scores = library.pick_base(members, tx, F.extract(ty, rate, 8192), rate, job.mode)
    outcome.base_id, outcome.base_sha256 = member["id"], member["sha256"]
    with tempfile.TemporaryDirectory() as workdir:
        base_sc, base_res, _, _, _ = verify.kernel_score(job.render_bin, base_model, vx, wet_hi, rate, job.mode,
                                                          workdir, "base", job.nam_version, truth=vy.numpy())
        baseline = (base_sc, base_res)
        progress.emit("baseline", 1, 1, scores=gates.live_scores(baseline[1]))
        # A capture has an aligned truth and no limit but class E, so it may use the wider LSTM the shipped
        # Tube Drive capture uses (1x32, ADR-0322); at the library's own width it starts from the base model.
        if job.hidden == base_model.hidden_size:
            model = copy.deepcopy(base_model)
        else:
            torch.manual_seed(job.seed)
            model = NamLstm(1, job.hidden)
        outcome.arch = f"lstm-1x{job.hidden}"
        fit = paired.fit_capture(model, (tx, ty), (vx, vy), rate, job.cfg, job.control, progress, baseline[0],
                                 job.good_enough, job.seed)
        outcome.stop = fit.pop("stop")
        progress.emit("verifying", 0, 1)
        sc, res, _, diff, _ = verify.kernel_score(job.render_bin, model, vx, wet_hi, rate, job.mode, workdir,
                                                   "candidate", job.nam_version, truth=vy.numpy())
        outcome.extra = {"base_scores": base_scores, "align_lag_samples": lag, "held_out_esr_torch": fit["esr"],
                         "best_step": fit["step"], "parity_max_abs_diff": diff}
        _finish(job, outcome, model, (sc, res), baseline, rate, workdir)
        progress.emit("verifying", 1, 1, scores=gates.live_scores(outcome.kept_res),
                      beats_baseline=outcome.kept == "neural")
    return outcome
