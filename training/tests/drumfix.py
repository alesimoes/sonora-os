# SPDX-License-Identifier: GPL-3.0-or-later
"""Known-truth fixtures for the drum trainer tests (plan §7): a voice, a chain, nothing recorded.

Truth = a generator voice T and a known Shape chain K. The owner's drum is another voice O
(body f0 offset, shorter decay) played with other velocities and noise; the reference is
K(T) (case S), the print is K(O) (case C). K is run through ShapeTwin, which tests/test_twin_stages.py
holds equal to the sample-by-sample port of the natives.
"""
import json
import os

import numpy as np

from drumtone import gen, shape, shape_fit
from drumtone.common import RATE
from sonora_train.wavio import write_wav

TRUTH_KICK = {
    "gate.threshold": -40.0, "gate.range": -30.0, "gate.release": 90.0, "transient.attack": 6.0,
    "transient.sustain": -3.0, "compressor.threshold": -18.0, "compressor.ratio": 4.0, "compressor.attack": 8.0,
    "compressor.release": 120.0, "saturator.drive": 6.0, "eq.bell1_freq": 60.0, "eq.bell1_gain": 4.0,
    "eq.bell2_freq": 250.0, "eq.bell2_gain": -3.0, "eq.bell3_freq": 3000.0, "eq.bell3_gain": 3.0,
    "eq.bell4_freq": 9000.0, "eq.bell4_gain": 0.0}


def owner_voice(cls):
    v = gen.default_voice(cls)
    if cls == "kick":
        v.update(f_end=v["f_end"] * 1.12, decay_ms=v["decay_ms"] * 0.75)
    else:
        v.update(f0=v["f0"] * 1.10, body_decay_ms=v["body_decay_ms"] * 0.8)
    return v


def apply_chain(values, hits):
    return shape_fit.shape_apply(shape.ShapeTwin(values=values), hits)


def write_case(tmp, cls="kick", mode="isolated", n_owner=10, n_ref=8, truth=None, seed=1, same_voice=False):
    """Writes the wavs and hit maps a trainer run reads; returns the argument list and the arrays."""
    truth = truth or TRUTH_KICK
    owner = gen.render_hits(cls, gen.default_voice(cls) if same_voice else owner_voice(cls), n_owner, seed=seed)
    ref_raw = gen.render_hits(cls, gen.default_voice(cls), n_ref, seed=seed + 100)
    files = {}
    track, onsets = gen.to_track(owner)
    files["owner"] = os.path.join(tmp, "owner.wav")
    write_wav(files["owner"], track.astype(np.float32), RATE)
    files["owner_map"] = os.path.join(tmp, "owner.hits.json")
    with open(files["owner_map"], "w") as f:
        json.dump(gen.hit_map(cls, onsets), f)
    args = ["--class", cls, "--mode", mode, "--owner-hits", files["owner_map"], "--owner-audio", files["owner"],
            "--out", os.path.join(tmp, "out")]
    if mode == "capture":
        printed = apply_chain(truth, owner)
        pt, _ = gen.to_track(printed)
        files["print"] = os.path.join(tmp, "print.wav")
        write_wav(files["print"], pt.astype(np.float32), RATE)
        args += ["--print-audio", files["print"]]
        return args, {"owner": owner, "target": printed}
    ref = apply_chain(truth, ref_raw)
    rt, ronsets = gen.to_track(ref)
    files["ref"] = os.path.join(tmp, "ref.wav")
    write_wav(files["ref"], rt.astype(np.float32), RATE)
    files["ref_map"] = os.path.join(tmp, "ref.hits.json")
    with open(files["ref_map"], "w") as f:
        json.dump(gen.hit_map(cls, ronsets), f)
    args += ["--reference-hits", files["ref_map"], "--reference-audio", files["ref"]]
    return args, {"owner": owner, "target": ref}
