# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/train.sh predictor <action> CONFIG [--workers N]

    data      render the training and validation rows (sonora-analyze render-batch)
    fit       train, export the ONNX file, write fit.json
    gate      measure the head against the search alone, write gate.json
    register  write the card and the manifest entry, ONLY when gate.json passed
    all       data, fit, gate (never register)

Everything goes to training/out/predictor/<name>-<config hash>/; nothing is
committed from there. Exit 0 done, 1 failed, 3 the gate did not pass.
"""
from __future__ import annotations

import argparse
import json
import os
import sys

from . import card, config, data, fit as fit_mod, gate as gate_mod


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(prog="train.sh predictor")
    ap.add_argument("action", choices=["data", "fit", "gate", "register", "all"])
    ap.add_argument("config")
    ap.add_argument("--workers", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    args = ap.parse_args(argv)
    cfg = config.load(args.config)
    out = config.out_dir(cfg)
    print(f"predictor: {cfg['name']}, config {config.config_sha256(cfg)[:12]}, output {out}", flush=True)

    def log(text):
        print(text, flush=True)

    if args.action in ("data", "all"):
        for split in ("train", "val"):
            paths = data.generate(cfg, split, args.workers)
            log(f"predictor: {split}: {len(paths)} clips rendered")
    if args.action in ("fit", "all"):
        report = fit_mod.fit(cfg, data.generate(cfg, "train", args.workers), data.generate(cfg, "val", args.workers), log)
        m = report["metric"]
        log(f"predictor: fit done: validation mean abs error {m['value']:.4f} (a blind guess scores "
            f"{m['blind_guess']:.4f}), export parity {report['export_parity_max_abs']:.2e}, "
            f"{report['model']['size_bytes']} bytes")
    if args.action in ("gate", "all"):
        report = json.loads((out / "fit.json").read_text())
        verdict = gate_mod.run(cfg, report, args.workers, log)
        log(f"predictor: gate: median saving {100 * verdict['median_saving']:.1f} % of evaluations "
            f"(needs {100 * verdict['min_median_saving']:.0f} %), {verdict['pairs_ending_worse']} of "
            f"{verdict['pairs']} pairs ended worse, {verdict['pairs_without_warm_start']} ran without the model; "
            f"to the off run's final cost: median {100 * verdict['median_saving_to_off_cost']:.1f} %")
        log("predictor: gate PASSED" if verdict["passed"] else "predictor: gate NOT passed: the head is not registered")
        return 0 if verdict["passed"] else 3
    if args.action == "register":
        return card.register(cfg, log)
    return 0


if __name__ == "__main__":
    sys.exit(main())
