# SPDX-License-Identifier: GPL-3.0-or-later
"""What a drum fit writes into --out: Shape values, the Timbre `.nam` files, the result and the card blocks.

  shape.json       the plugin's own parameter ids and the values fitted (ShapeAmount excluded: the plugin's)
  timbre.nam       the feather WaveNet (absent when the network did not beat Shape alone)
  timbre_eco.nam   the 1x16 LSTM distilled from it, for when feather is refused at load (class E)
  result.json      the report the analyze pass reads: tier, kept, scores, feature rows, files, timings
  timbre.card.json the `training`, `tonematch` and `tonematch_drum` blocks of ADR-0321/0323/0325 §4

The `training` block says what produced the weights and under which licence;
a fit against a third-party reference (modes S and M) is a personal,
non-commercial asset (ADR-0323: the reference record's licence is unclear, so
the weights never ship), a fit on the owner's own raw/print pair is theirs.
"""
import json
import os
import re
import subprocess

from .common import RATE
from .shape import GATE_OFF_DB

PIPELINE = "training/drumtone"
MODE_CEILING = {"capture": "exact", "isolated": "matched", "mix": "approximate"}
TIER_ORDER = ("exact", "matched", "approximate", "not_reached")

# Shape key -> the Tone Match Drum plugin's parameter id (plugin_state.h, ADR-0325 §3).
PLUGIN_IDS = {
    "gate.threshold": "gate_threshold_db", "gate.range": "gate_range_db", "gate.release": "gate_release_ms",
    "transient.attack": "transient_attack_db", "transient.sustain": "transient_sustain_db",
    "compressor.threshold": "comp_threshold_db", "compressor.ratio": "comp_ratio",
    "compressor.attack": "comp_attack_ms", "compressor.release": "comp_release_ms",
    "saturator.drive": "sat_drive_db",
    **{f"eq.bell{b}_freq": f"eq{b}_freq_hz" for b in range(1, 5)},
    **{f"eq.bell{b}_gain": f"eq{b}_gain_db" for b in range(1, 5)},
}


def git_head():
    try:
        return subprocess.run(["git", "rev-parse", "HEAD"], capture_output=True, text=True, check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def write_json(path, doc):
    with open(path, "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1, sort_keys=False)
        f.write("\n")


def shape_document(values):
    plug = {PLUGIN_IDS[k]: v for k, v in values.items()}
    if values["gate.threshold"] <= GATE_OFF_DB:
        plug["gate_threshold_db"] = -96.0   # the plugin's "off"
    return {"schema": 1, "plugin_ids": plug, "native": dict(values)}


def pick_tier(mode, rows, esr_value):
    """The best tier whose gates the rows meet, never above the case's ceiling (ADR-0324 §4)."""
    ceiling = MODE_CEILING[mode]
    gated = [r for r in rows if r["gate"] > 0.0]
    if all(r["passed"] for r in gated) and (mode != "capture" or (esr_value is not None and esr_value <= 0.03)):
        return ceiling
    return "not_reached"


def training_block(opts, hashes, seed, torch_version, metric, use):
    return {
        "pipeline": PIPELINE, "pipeline_commit": git_head(),
        "config_sha256": hashes["config"],
        "datasets": hashes["datasets"],
        "seed": seed, "framework": "torch==" + torch_version.split("+")[0],
        "metric": metric, "weights_licence": "GPL-3.0-or-later", "use": use,
    }


def is_non_commercial(licence):
    """CC-BY-NC-4.0, "personal_non_commercial" and the like; "unclear" is not NC (but a reference fit is personal anyway)."""
    flat = licence.upper().replace("-", "").replace("_", "").replace(" ", "")
    return "NC" in re.split(r"[-_ .]", licence.upper()) or "NONCOMMERCIAL" in flat


def card_blocks(result, opts, hashes, torch_version):
    third_party = opts.mode != "capture"
    use = "personal_non_commercial" if third_party else "distributable"
    if any(is_non_commercial(s.split("=", 1)[-1]) for s in opts.separators):
        use = "personal_non_commercial"
    scores = {r["name"]: round(r["residual"], 4) for r in result["features"]}
    if result.get("esr_held_out") is not None:
        scores = {"esr": round(result["esr_held_out"], 5), **scores}
    tonematch = {
        "mode": opts.mode, "reference_sha256": hashes["reference"], "di_take_id": opts.owner_take_id,
        "region": {"start_s": opts.reference_offset_s, "end_s": opts.reference_offset_s + result["reference_seconds"]},
        "base_model_id": result["base_model_id"], "baseline_score": round(result["baseline_score"], 5),
        "scores": scores, "tier": result["tier"], "licence_label": use,
    }
    if result.get("eco_sha256"):
        tonematch["eco_variant_sha256"] = result["eco_sha256"]
    drum = {"class": opts.cls, "hits_used": result["hits_used"],
            "separators": [{"id": s.split("=", 1)[0], "licence": s.split("=", 1)[-1] if "=" in s else "unclear"}
                           for s in opts.separators],
            "blend": 0.0}
    metric = {"name": "esr" if opts.mode == "capture" else "hit_distribution_loss",
              "value": round(result["esr_held_out"] if opts.mode == "capture" and result.get("esr_held_out")
                             is not None else result["neural_score"], 5),
              "test_set_sha256": hashes["held_out"]}
    return {"training": training_block(opts, hashes, result["seed"], torch_version, metric, use),
            "tonematch": tonematch, "tonematch_drum": drum}


def card_document(result, opts, hashes, torch_version):
    return {"id": f"sonora-drum-timbre-{opts.cls}-{hashes['config'][:12]}", "kind": "capture",
            "source": "trained_by_sonora", "rate": RATE,
            "file": {"name": "timbre.nam", "sha256": result["nam_sha256"], "size": result["nam_bytes"]},
            **card_blocks(result, opts, hashes, torch_version)}


def ensure_dir(path):
    os.makedirs(path, exist_ok=True)
    return path
