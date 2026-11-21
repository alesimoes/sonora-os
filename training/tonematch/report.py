# SPDX-License-Identifier: GPL-3.0-or-later
"""The report and the card (ADR-0323 sections 4 and 6; ADR-0321 `training` block).

The report file carries exactly the keys of `TonematchNeuralReport`
(schema, mode, tier, kept, stop, baseline_score, [neural_score, model],
features). What only a maintainer needs (timings, parity, which base model,
the history) goes to a second file, `<report>.trainer.json`, so a reader of
the first never meets a key it does not know. Nothing here stores audio or a
file name: the reference is its sha256.
"""
import json
import math

from . import assets
from .gates import feature_rows


def _score(v):
    return round(float(v), 5) if math.isfinite(v) else 1e9


def build_report(job, outcome):
    """The ADR-0323 report dict. `outcome` is pipeline.Outcome."""
    rep = {"schema": 1, "mode": job.mode, "tier": outcome.tier, "kept": outcome.kept, "stop": outcome.stop,
           "baseline_score": _score(outcome.baseline_score)}
    if outcome.kept == "neural":
        rep["neural_score"] = _score(outcome.neural_score)
        model = {"sha256": outcome.sha, "path": assets.model_relative_path(outcome.sha), "architecture": "lstm"}
        if outcome.eco_sha:
            model["eco_sha256"] = outcome.eco_sha
            model["eco_path"] = assets.model_relative_path(outcome.eco_sha)
        rep["model"] = model
    rep["features"] = feature_rows(outcome.kept_res, job.mode)
    return rep


def build_card(job, outcome):
    """Sidecar card: ADR-0069 fields, the ADR-0321 `training` block, the ADR-0323 `tonematch` block."""
    nc = job.licence_label == "personal_non_commercial"
    metric = ({"name": "esr", "value": round(outcome.kept_res["esr"], 5), "test_set_sha256": job.ref_sha256}
              if job.mode == "capture" and outcome.kept_res.get("esr") is not None
              else {"name": "tone_score", "value": _score(outcome.neural_score), "test_set_sha256": job.ref_sha256})
    datasets = [{"id": "reference", "sha256": job.ref_sha256, "licence": "owner-provided, not stored",
                 "source": "owner"},
                {"id": "di", "sha256": job.di_sha256, "licence": "owner", "source": "owner"},
                {"id": outcome.base_id, "sha256": outcome.base_sha256, "licence": "own", "source": "generated"}]
    block = {"mode": job.mode, "reference_sha256": job.ref_sha256, "di_take_id": job.di_take_id,
             "region": {"start_s": float(job.region[0]), "end_s": float(job.region[1])},
             "base_model_id": outcome.base_id, "baseline_score": _score(outcome.baseline_score),
             "scores": {k: float(v) for k, v in outcome.scores.items()}, "tier": outcome.tier,
             "licence_label": job.licence_label}
    if job.separator_id:
        block["separator_id"] = job.separator_id
        block["separator_licence"] = job.separator_licence
    if outcome.eco_sha:
        block["eco_variant_sha256"] = outcome.eco_sha
    return {
        "id": outcome.sha, "name": f"Tone Match model {outcome.sha[:8]}", "kind": "capture",
        "source": "trained_by_sonora",
        "capture": {"architecture": outcome.arch, "sample_rate": int(job.rate)},
        "file": {"name": f"{outcome.sha}.nam", "sha256": outcome.sha, "size": outcome.size},
        "training": {
            "pipeline": "training/tonematch", "pipeline_commit": job.pipeline_commit,
            "config_sha256": job.config_sha256, "datasets": datasets, "seed": job.seed,
            "framework": job.framework, "metric": metric,
            "weights_licence": "owner-session (fitted to the owner's reference; stays in the session)",
            "use": "personal_non_commercial" if nc else "distributable",
        },
        "tonematch": block,
    }


def write_json(path, doc):
    with open(path, "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)
        f.write("\n")
