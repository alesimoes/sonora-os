# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/train.sh card CONFIG: write brain/models/<id>.md and print the manifest entry.

The card is made from out/<name>/report.json (what the trainer measured) and
the exported file on disk, so no hash or metric is typed by hand. Policy
(name deny list, licence, ESR) is then checked by `ampcab-card-check`.
"""
import json
import os
import sys

from .dataset import sha256_files

PROCESSOR = "Sonora Tube Drive (plugins/native/tube)"


def card_json(cfg, report, nam_path):
    size = os.path.getsize(nam_path)
    return {
        "id": cfg["name"],
        "name": cfg["export"]["name"],
        "kind": "capture",
        "source": "trained_by_sonora",
        "unit": {"type": PROCESSOR + ", drive preset", "serial": cfg["card"]["processor_version"], "ownership": "owned"},
        "settings": cfg["card"]["settings"],
        "rig": "rendered offline by neural-render (plugins/native/tools/neural-render) at 48 kHz, mono; "
               "no recording, no third-party audio",
        "date": cfg["card"]["date"],
        "third_party": None,
        "capture": {"architecture": f"lstm-{cfg['model']['num_layers']}x{cfg['model']['hidden_size']}",
                    "sample_rate": int(report["rate"]), "esr_held_out": round(report["test_esr_kernel"], 5),
                    "train_commit": report["pipeline_commit"]},
        "file": {"name": os.path.basename(nam_path), "sha256": sha256_files(nam_path), "size": size},
        "training": {
            "pipeline": "training/sonora_train",
            "pipeline_commit": report["pipeline_commit"],
            "config_sha256": report["config_sha256"],
            "datasets": [{"id": f"{cfg['name']}-{n}", "sha256": d["sha256"], "licence": "own", "source": "generated"}
                         for n, d in report["datasets"].items() if n != "test"],
            "seed": report["seed"],
            "framework": "torch==" + report["torch"].split("+")[0],
            "metric": {"name": "esr", "value": round(report["test_esr_kernel"], 5),
                       "test_set_sha256": report["datasets"]["test"]["sha256"]},
            "weights_licence": "GPL-3.0-or-later",
            "use": "distributable",
        },
    }


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 1:
        print("usage: card CONFIG", file=sys.stderr)
        return 2
    config = os.path.abspath(argv[0])
    here = os.path.dirname(config)
    with open(config, encoding="utf-8") as f:
        cfg = json.load(f)
    out = os.path.normpath(os.path.join(here, "..", "out", cfg["name"]))
    with open(os.path.join(out, "report.json"), encoding="utf-8") as f:
        report = json.load(f)
    nam = os.path.normpath(os.path.join(here, cfg["export"]["path"]))
    card = card_json(cfg, report, nam)
    root = os.path.normpath(os.path.join(here, "..", ".."))
    md = os.path.join(root, "brain", "models", cfg["name"] + ".md")
    with open(os.path.join(here, cfg["card"]["template"]), encoding="utf-8") as f:
        body = f.read().replace("@@JSON@@", json.dumps(card, indent=2))
    with open(md, "w", encoding="utf-8") as f:
        f.write(body)
    entry = {"id": card["id"], "version": cfg["card"]["version"], "sha256": card["file"]["sha256"],
             "size": card["file"]["size"], "card": f"brain/models/{cfg['name']}.md"}
    print(f"wrote {md}")
    print("manifest entry:", json.dumps(entry))
    return 0


if __name__ == "__main__":
    sys.exit(main())
