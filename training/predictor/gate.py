# SPDX-License-Identifier: GPL-3.0-or-later
"""The ship gate (plan ai.tone_match_predictor section 7, P5): measured.

`sonora-analyze predictor-gate` runs the product's search without and with
the head on held-out targets (clips and settings no training row used), the
same generator seed for both runs. For each pair this takes

    V      the off run's final verdict (the worst of its residuals)
    E_off  the evaluation at which the off run first reached V
    E_warm the evaluation at which the warm run first reached V or better
    saving 1 - E_warm / E_off

and the head passes when the median saving is at least the configured share
(30 %) and no pair ends with a worse verdict than the search alone. A warm
run that never reaches V counts as worse. The plan also asks for 10 real
reference regions of owner material; this script has none and says so in the
report: the gate it decides is the synthetic half.
"""
from __future__ import annotations

import json
import os
import statistics
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from . import config, data

ORDER = {"green": 0, "amber": 1, "red": 2}


def first_at(trace: dict, verdict: str) -> int:
    """The first evaluation at `verdict` or better; 0 = never."""
    if verdict == "red":
        return 1
    hits = [trace["first_green"]] if verdict == "green" else [trace["first_amber"], trace["first_green"]]
    hits = [h for h in hits if h > 0]
    return min(hits) if hits else 0


def judge(rows: list[dict], min_median_saving: float) -> dict:
    savings, worse, unused, cost_savings = [], 0, 0, []
    table = {"green": 0, "amber": 0, "red": 0}
    for r in rows:
        if not r["used"]:
            unused += 1
        v = r["off"]["verdict"]
        table[v] += 1
        e_off = first_at(r["off"], v)
        e_warm = first_at(r["warm"], v)
        if ORDER[r["warm"]["verdict"]] > ORDER[v] or e_warm == 0:
            worse += 1
            savings.append(-1.0)
        else:
            savings.append(1.0 - e_warm / e_off)
        # Beside the verdicts: evaluations the warm run needed for the off
        # run's final cost, against all the off run spent.
        reach = r["reach_off_cost"]
        cost_savings.append(1.0 - reach / r["off"]["evaluations"] if reach > 0 else -1.0)
    median = statistics.median(savings) if savings else 0.0
    return {
        "pairs": len(rows), "median_saving": median, "mean_saving": statistics.fmean(savings) if savings else 0.0,
        "pairs_ending_worse": worse, "pairs_without_warm_start": unused,
        "off_final_verdicts": table,
        "median_saving_to_off_cost": statistics.median(cost_savings) if cost_savings else 0.0,
        "pairs_never_reaching_off_cost": sum(1 for c in cost_savings if c < 0),
        "min_median_saving": min_median_saving,
        "passed": bool(rows) and unused == 0 and worse == 0 and median >= min_median_saving,
    }


def local_manifest(cfg: dict, fit_report: dict) -> Path:
    """A per-machine manifest naming the candidate, for the gate run only."""
    out = config.out_dir(cfg)
    entry = manifest_entry(cfg, fit_report)
    path = out / "gate-manifest.json"
    path.write_text(json.dumps({"schema": 1, "models": [entry]}, indent=1))
    return path


def manifest_entry(cfg: dict, fit_report: dict) -> dict:
    m = fit_report["model"]
    return {
        "name": cfg["name"], "version": fit_report["config_sha256"][:12], "file": m["file"],
        # The manifest wants an https URL; this file was trained on this
        # machine and is published nowhere, and the URL says so.
        "url": "https://localhost/trained-on-this-machine", "sha256": m["sha256"], "size_bytes": m["size_bytes"],
        "licence": "GPL-3.0-or-later", "licence_url": "https://www.gnu.org/licenses/gpl-3.0.html",
        "weights_status": "cleared",
        "training_data_note": "Trained by Sonora on synthetic clips rendered through Sonora's own native chain "
                              "(sonora-analyze render-batch); no third-party audio or weights.",
        "card": f"brain/models/{cfg['name']}.md", "onnx_opset": 13,
        "input": {"sample_rate": 48000, "channels": 1, "layout": "param_mlp_v1"},
        "outputs": ["prediction"], "ort_min_api": 21,
        "attribution": "Sonora project, GPL-3.0-or-later.",
    }


def _shard(analyze: str, env: dict, job: dict, out: Path) -> list[dict]:
    if not out.exists():
        job_file = out.with_suffix(".job.json")
        job_file.write_text(json.dumps(job, sort_keys=True))
        r = subprocess.run([analyze, "predictor-gate", str(job_file), "--out", str(out)], capture_output=True,
                           text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"predictor-gate failed for {job_file.name}: {r.stderr.strip()[-600:]}")
    lines = out.read_text().splitlines()
    return [json.loads(line) for line in lines[1:]]


def run(cfg: dict, fit_report: dict, workers: int, log=print) -> dict:
    g = cfg["gate"]
    out = config.out_dir(cfg)
    folder = out / "gate"
    folder.mkdir(exist_ok=True)
    analyze = config.find_analyze()
    env = dict(os.environ, SONORA_MODELS_LOCAL_MANIFEST=str(local_manifest(cfg, fit_report)),
               SONORA_MODELS_DIR=str(out))
    env.pop("SONORA_DSP_QUICK", None)
    per_clip = -(-g["targets"] // len(g["clips"]))
    jobs = []
    # One process per target: a search is a few hundred renders.
    for clip in g["clips"]:
        for k in range(per_clip):
            job = {"schema": 1, "class": cfg["class"], "seed": data.settings_seed(g["settings_seed"], clip),
                   "first": k, "count": 1, "budget": g["budget"], "rng_seeds": g["rng_seeds"],
                   "source": {"kind": "synthetic", "seconds": cfg["data"]["clip_seconds"], "seed": clip}}
            jobs.append((job, folder / f"gate-{clip}-{k}.jsonl"))
    jobs = jobs[:g["targets"]]
    log(f"predictor: gate: {len(jobs)} targets x {len(g['rng_seeds'])} seeds, budget {g['budget']}")
    with ThreadPoolExecutor(max_workers=workers) as pool:
        rows = [r for part in pool.map(lambda j: _shard(analyze, env, *j), jobs) for r in part]
    verdict = judge(rows, float(g["min_median_saving"]))
    verdict.update({"targets": len(jobs), "rng_seeds": g["rng_seeds"], "budget": g["budget"],
                    "real_reference_regions": 0,
                    "note": "synthetic targets only: the plan's 10 real reference regions of owner material "
                            "were not available to this run",
                    "model_sha256": fit_report["model"]["sha256"], "config_sha256": fit_report["config_sha256"]})
    (out / "gate.json").write_text(json.dumps(verdict, indent=1))
    return verdict
