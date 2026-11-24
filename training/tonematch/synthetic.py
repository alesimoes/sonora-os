# SPDX-License-Identifier: GPL-3.0-or-later
"""Known-truth material for the tests and the acceptance runs (plan section 7).

The truth is Sonora Tube Drive at settings we choose; the signals are the
plucked strings of neural-render (Karplus-Strong, our own synthesis). Three
performances come out of different seeds: A is what the "reference" is
played from, B is the owner's DI, C is held out to measure the fit against
the truth's real answer. The baseline chain is the same stage at *wrong*
settings, standing for a CMA-ES result that is close but not exact. Nothing
here is third-party audio.
"""
import json
import os
import subprocess

from sonora_train.wavio import read_wav

PLUCK = {"kind": "pluck", "midi_min": 40, "midi_max": 76, "dbfs_min": -36, "dbfs_max": -3, "count": 1}
BASE_PARAMS = {"drive": 12, "output": 0, "mix": 100, "auto_level": 1, "quality": 1, "noise": 0, "hum": 0,
               "transformer": 0, "sag": 100}


def pluck_set(seed, notes, seconds=2.0):
    return [dict(PLUCK, seed=seed, notes=notes, seconds=seconds)]


def render(render_bin, workdir, name, params, sets):
    """Renders `sets` ({name: [signal specs]}) through tube at `params`; returns {set: (in, out)} float arrays."""
    os.makedirs(os.path.join(workdir, name), exist_ok=True)
    job = {"format": "sonora-neural-render-1", "processor": "tube", "rate": 48000, "block": 128,
           "gap_seconds": 0.25, "params": dict(BASE_PARAMS, **params), "sets": sets}
    job_path = os.path.join(workdir, name + ".job.json")
    with open(job_path, "w", encoding="utf-8") as f:
        json.dump(job, f)
    subprocess.run([render_bin, "render", job_path, os.path.join(workdir, name)], check=True,
                   stdout=subprocess.DEVNULL)
    out = {}
    for s in sets:
        x, _ = read_wav(os.path.join(workdir, name, f"{s}.in.wav"))
        y, _ = read_wav(os.path.join(workdir, name, f"{s}.out.wav"))
        out[s] = (x, y)
    return out


def known_truth(render_bin, workdir, truth, teacher, notes=(5, 5, 5)):
    """Reference (A), owner DI (B), held-out (C) through `truth`, and B through the wrong-settings `teacher`.

    Returns a dict with arrays: ref (truth(A)), di_b, truth_b, teacher_b, di_c, truth_c.
    """
    sets = {"A": pluck_set(11, notes[0]), "B": pluck_set(22, notes[1]), "C": pluck_set(33, notes[2])}
    t = render(render_bin, workdir, "truth", truth, sets)
    w = render(render_bin, workdir, "teacher", teacher, {"B": sets["B"]})
    return {"ref": t["A"][1], "di_a": t["A"][0], "di_b": t["B"][0], "truth_b": t["B"][1], "teacher_b": w["B"][1],
            "di_c": t["C"][0], "truth_c": t["C"][1]}
