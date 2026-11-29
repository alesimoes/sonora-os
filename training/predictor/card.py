# SPDX-License-Identifier: GPL-3.0-or-later
"""The model card (ADR-0321) and the manifest entry of a head that passed.

`register` refuses unless gate.json of this exact configuration and model
says the gate passed: a head that did not pass is never written to
plugins/native/models/manifest.json, and no card claims it.
"""
from __future__ import annotations

import datetime
import json
import shutil

from . import config, gate

CARD = """# Model card: {name}

A small MLP that reads the features Tone Match measures on a reference region
and proposes the chain settings the tone search starts from (ADR-0310). It
never decides the result: the search does, with the same residuals and
verdicts as without it. Offline, inside `sonora-analyze`; never real-time.

- Input: `features` [1, {inputs}] float32, the feature vector of
  `training/predictor/schema.md`; the graph normalises it itself.
- Output: `prediction` [1, {outputs}]: {rows} normalised settings, then as many
  log-sigmas (the search's initial step per setting).
- Trained by Sonora on synthetic data only: seeded clips rendered through
  Sonora's own native chain by `sonora-analyze render-batch` and measured by
  Sonora's own analysers. No recording, no third-party audio, no third-party
  weights. Weights are GPL-3.0-or-later like the rest of Sonora.

Gates, as measured on {date} (commands: `tools/train.sh predictor all {config}`):

| Gate | Figure |
|---|---|
| Export against PyTorch, largest difference | {parity:.2e} (bar 1e-4) |
| Validation mean absolute error, normalised | {mae:.4f} (a blind guess: {blind:.4f}) |
| Search evaluations saved, median of {pairs} pairs | {saving:.1f} % (bar {bar:.0f} %) |
| Pairs ending with a worse verdict than the search alone | {worse} (bar 0) |

Not determined: the saving on real reference recordings (the plan's 10 owner
regions were not measured; the targets above are synthetic). The two EQs of
the chain share one output row each, as the runtime layout defines.

```card-json
{card_json}
```
"""


def register(cfg: dict, log=print) -> int:
    out = config.out_dir(cfg)
    try:
        fit_report = json.loads((out / "fit.json").read_text())
        verdict = json.loads((out / "gate.json").read_text())
    except OSError as e:
        log(f"predictor: register: {e}: run fit and gate first")
        return 1
    same = (verdict.get("model_sha256") == fit_report["model"]["sha256"] and
            verdict.get("config_sha256") == config.config_sha256(cfg))
    if not same or not verdict.get("passed"):
        log("predictor: register refused: the gate did not pass for this model and configuration "
            f"(median saving {100 * verdict.get('median_saving', 0):.1f} %, "
            f"{verdict.get('pairs_ending_worse', '?')} pairs ended worse)")
        return 3
    if fit_report["export_parity_max_abs"] > 1e-4:
        log("predictor: register refused: the export differs from PyTorch by more than 1e-4")
        return 3

    entry = gate.manifest_entry(cfg, fit_report)
    models = config.ROOT / "plugins" / "native" / "models"
    shutil.copyfile(out / fit_report["model"]["file"], models / fit_report["model"]["file"])
    manifest_path = models / "manifest.json"
    manifest = json.loads(manifest_path.read_text())
    manifest["models"] = [m for m in manifest["models"] if m["name"] != entry["name"]] + [entry]
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")

    training = {
        "pipeline": "training/predictor", "pipeline_commit": config.git_commit(),
        "config_sha256": fit_report["config_sha256"],
        "datasets": [{"id": f"{cfg['name']}-train", "sha256": fit_report["datasets"]["train_sha256"],
                      "licence": "own", "source": "generated"}],
        "seed": cfg["seed"], "framework": fit_report["framework"],
        "metric": {"name": fit_report["metric"]["name"], "value": fit_report["metric"]["value"],
                   "test_set_sha256": fit_report["datasets"]["val_sha256"]},
        "weights_licence": "GPL-3.0-or-later", "use": "distributable",
    }
    card_json = {"id": cfg["name"], "kind": "model", "source": "trained_by_sonora",
                 "file": {"name": fit_report["model"]["file"], "sha256": fit_report["model"]["sha256"],
                          "size": fit_report["model"]["size_bytes"]},
                 "training": training}
    text = CARD.format(name=cfg["name"], inputs=fit_report["inputs"], outputs=fit_report["outputs"],
                       rows=fit_report["outputs"] // 2, date=datetime.date.today().isoformat(),
                       config=cfg["_path"].replace(str(config.ROOT) + "/", ""),
                       parity=fit_report["export_parity_max_abs"], mae=fit_report["metric"]["value"],
                       blind=fit_report["metric"]["blind_guess"], pairs=verdict["pairs"],
                       saving=100 * verdict["median_saving"], bar=100 * verdict["min_median_saving"],
                       worse=verdict["pairs_ending_worse"], card_json=json.dumps(card_json, indent=2))
    (config.ROOT / "brain" / "models" / f"{cfg['name']}.md").write_text(text)
    log(f"predictor: registered {entry['name']} {entry['version']} in {manifest_path}")
    return 0
