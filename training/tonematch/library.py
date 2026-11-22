# SPDX-License-Identifier: GPL-3.0-or-later
"""The base-model library (ADR-0324 section 2, step 2; plan slice N1b).

Feather LSTMs trained by us on our own processor at a few settings, committed
(each is a few kilobytes, far under the 2 MB limit) with a manifest that pins
every file by sha256 and says what produced it. The fine-tune starts from the
member whose output on the owner's DI is nearest the reference in the tone
features (the same score the gates use), not from a random initialisation:
the fit then needs hundreds of steps instead of tens of thousands.

Today every member is a render of Sonora Tube Drive at a different Drive
setting: tube is the only processor neural-render can render. More members
(the other natives, DI-corpus captures under their licences, per-machine NC
material with the NC label) are listed in the README as what remains.

    tools/train.sh library build [--epochs N] [--only ID]
"""
import argparse
import copy
import hashlib
import json
import os
import sys

import torch

from sonora_train.dataset import load_pair, render_dataset
from sonora_train.model import NamLstm
from sonora_train.nam_io import export_nam, read_nam
from sonora_train.trainer import train

from .runner import model_output, score_output

HERE = os.path.dirname(os.path.abspath(__file__))
TRAIN_DIR = os.path.normpath(os.path.join(HERE, ".."))
LIBRARY_DIR = os.path.join(TRAIN_DIR, "base_library")
MEMBERS = (
    # id, drive dB (output 0, transformer 0, noise and hum 0): clean, crunch, lead
    ("sonora-tube-base-clean", 0.0),
    ("sonora-tube-base-crunch", 12.0),
    ("sonora-tube-base-lead", 24.0),
)
ARCH = {"num_layers": 1, "hidden_size": 16}
TRAIN_CFG = {"epochs": 24, "batch": 32, "seq": 2048, "warmup": 512, "lr": 0.008, "lr_final": 0.0003,
             "preemph": 0.85, "weight_pre": 1.0, "weight_plain": 1.0, "clip": 5.0, "eval_chunk": 8192,
             "eval_batch": 64, "epoch_fraction": 0.5}


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        h.update(f.read())
    return h.hexdigest()


class LibraryError(Exception):
    pass


def load_library(directory=LIBRARY_DIR):
    """The manifest's members, each file checked against its pinned sha256. Raises LibraryError on any mismatch."""
    path = os.path.join(directory, "manifest.json")
    try:
        with open(path, encoding="utf-8") as f:
            manifest = json.load(f)
    except (OSError, ValueError) as e:
        raise LibraryError(f"cannot read the base library manifest {path}: {e}")
    if manifest.get("schema") != 1:
        raise LibraryError("base library manifest: unknown schema")
    members = []
    for m in manifest["models"]:
        nam = os.path.join(directory, m["file"])
        if not os.path.isfile(nam) or sha256_file(nam) != m["sha256"]:
            raise LibraryError(f"base model {m['id']}: file missing or its sha256 differs from the manifest")
        if m.get("use") != "distributable":
            raise LibraryError(f"base model {m['id']}: only distributable models may be committed here")
        members.append(dict(m, path=nam))
    if not members:
        raise LibraryError("base library is empty")
    return members


def pick_base(members, di, ref_bundle, rate, mode):
    """The member whose output on the DI scores best against the reference. Returns (member, model, scores)."""
    scores, best = {}, None
    for m in members:
        model, file_rate = read_nam(m["path"])
        if file_rate != rate:
            continue
        out = model_output(model, di, rate)
        sc, _ = score_output(ref_bundle, out, rate, mode)
        scores[m["id"]] = sc
        if best is None or sc < best[0]:
            best = (sc, m, model)
    if best is None:
        raise LibraryError(f"no base model at {rate:.0f} Hz")
    return best[1], best[2], scores


def _job_for(drive, base_job):
    job = copy.deepcopy(base_job)
    job["params"]["drive"] = drive
    return job


def build(render_bin, only=None, epochs=None, device="cpu"):
    base_job_path = os.path.join(TRAIN_DIR, "signals", "tube_drive.json")
    with open(base_job_path, encoding="utf-8") as f:
        base_job = json.load(f)
    out_root = os.path.join(TRAIN_DIR, "out", "library")
    os.makedirs(out_root, exist_ok=True)
    os.makedirs(LIBRARY_DIR, exist_ok=True)
    entries = []
    for member_id, drive in MEMBERS:
        if only and member_id != only:
            continue
        job_path = os.path.join(out_root, member_id + ".job.json")
        with open(job_path, "w", encoding="utf-8") as f:
            json.dump(_job_for(drive, base_job), f)
        sets, rate = render_dataset(render_bin, job_path, os.path.join(out_root, member_id))
        cfg = dict(TRAIN_CFG, epochs=epochs or TRAIN_CFG["epochs"])
        torch.manual_seed(20261121)
        model = NamLstm(**ARCH)
        result = train(model, load_pair(sets["train"]), load_pair(sets["val"]), cfg, device, seed=20261121,
                       log=lambda s: print(member_id, s, flush=True))
        nam = os.path.join(LIBRARY_DIR, member_id + ".nam")
        export_nam(model, nam, rate, member_id, note=f"Base model of the Tone Match library: Sonora Tube Drive at "
                   f"Drive {drive:g} dB (ADR-0324). Generated by neural-render, no third-party audio.")
        entries.append({"id": member_id, "file": member_id + ".nam", "sha256": sha256_file(nam),
                        "architecture": "lstm-1x16", "rate": int(rate), "source": "generated", "licence": "own",
                        "use": "distributable", "weights_licence": "GPL-3.0-or-later",
                        "truth": {"processor": "tube", "params": job_with(drive)},
                        "val_esr_torch": round(result["best_val_esr"], 5), "train_seconds": round(result["seconds"])})
        print(f"{member_id}: val ESR {result['best_val_esr']:.5f}, {result['seconds']:.0f} s", flush=True)
    if only:
        try:
            old = {m["id"]: m for m in json.load(open(os.path.join(LIBRARY_DIR, "manifest.json")))["models"]}
        except (OSError, ValueError):
            old = {}
        old.update({e["id"]: e for e in entries})
        entries = [old[k] for k, _ in MEMBERS if k in old]
    with open(os.path.join(LIBRARY_DIR, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump({"schema": 1, "models": entries}, f, indent=1)
        f.write("\n")
    return entries


def job_with(drive):
    return {"drive": drive, "output": 0, "mix": 100, "auto_level": 1, "quality": 1, "noise": 0, "hum": 0,
            "transformer": 0, "sag": 100}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("action", choices=["build", "check"])
    ap.add_argument("--epochs", type=int)
    ap.add_argument("--only")
    args = ap.parse_args(argv)
    if args.action == "check":
        for m in load_library():
            print(f"ok {m['id']} {m['sha256'][:12]} {m['architecture']}")
        return 0
    build(os.environ["NEURAL_RENDER"], args.only, args.epochs)
    return 0


if __name__ == "__main__":
    sys.exit(main())
