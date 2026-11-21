# SPDX-License-Identifier: GPL-3.0-or-later
"""The Shape stage: its parameters (the plugin's own ids) and the differentiable chain.

Signal order is the drum profile's (plugins/analyze drum_profiles.h):
gate -> four EQ bells -> transient -> compressor -> saturator. A parameter
lives in [0, 1] (`u`) and maps to its native range linearly or on a log
axis, so one optimiser step size suits a dB and a frequency alike.
"""
import json
import math

import torch

from . import twin_stages as st

# key, native plugin, native id, lo, hi, log axis, default (the plugin's "off")
SPEC = [
    ("gate.threshold", "gate", "threshold", -80.0, 0.0, False, -80.0),
    ("gate.range", "gate", "range", -80.0, 0.0, False, -80.0),
    ("gate.release", "gate", "release", 1.0, 2000.0, True, 100.0),
    ("transient.attack", "transient", "attack", -15.0, 15.0, False, 0.0),
    ("transient.sustain", "transient", "sustain", -15.0, 15.0, False, 0.0),
    ("compressor.threshold", "compressor", "threshold", -60.0, 0.0, False, 0.0),
    ("compressor.ratio", "compressor", "ratio", 1.0, 20.0, True, 1.0),
    ("compressor.attack", "compressor", "attack", 0.05, 300.0, True, 10.0),
    ("compressor.release", "compressor", "release", 5.0, 3000.0, True, 150.0),
    ("saturator.drive", "saturator", "drive", 0.0, 36.0, False, 0.0),
]
EQ_DEFAULT_FREQS = (60.0, 400.0, 2500.0, 8000.0)   # the plugin's own defaults (plugin_state.cpp)
for _b in range(1, 5):
    SPEC.append((f"eq.bell{_b}_freq", "eq", f"bell{_b}_freq", 20.0, 20000.0, True, EQ_DEFAULT_FREQS[_b - 1]))
    SPEC.append((f"eq.bell{_b}_gain", "eq", f"bell{_b}_gain", -18.0, 18.0, False, 0.0))

KEYS = [s[0] for s in SPEC]
_BY_KEY = {s[0]: s for s in SPEC}
GATE_OFF_DB = -80.0   # a threshold at the floor is "gate off" (the plugin's -96 = off)
EQ_SEED_GAIN_DB = 0.05
EQ_SNAP_DB = 0.1      # a fitted bell closer to 0 dB than this is written as 0 (no band)


def to_native(key, u):
    _, _, _, lo, hi, log, _ = _BY_KEY[key]
    if log:
        return torch.exp(math.log(lo) + u * (math.log(hi) - math.log(lo)))
    return lo + u * (hi - lo)


def from_native(key, value):
    _, _, _, lo, hi, log, _ = _BY_KEY[key]
    value = min(max(float(value), lo), hi)
    if log:
        return (math.log(value) - math.log(lo)) / (math.log(hi) - math.log(lo))
    return (value - lo) / (hi - lo)


class ShapeTwin(torch.nn.Module):
    def __init__(self, rate=48000, values=None):
        super().__init__()
        self.rate = rate
        self.u = torch.nn.ParameterDict({k.replace(".", "__"): torch.nn.Parameter(
            torch.tensor(from_native(k, _BY_KEY[k][6]), dtype=torch.float64)) for k in KEYS})
        self.gate_threshold_db = GATE_OFF_DB      # a hard search variable, not a Parameter
        self._mask_cache = None
        # A bell at exactly 0 dB has a zero gradient (the boost/cut flip is a kink there): seed it just off zero.
        self.set_native({f"eq.bell{b}_gain": EQ_SEED_GAIN_DB for b in range(1, 5)})
        if values:
            self.set_native(values)

    def native(self, key):
        return to_native(key, self.u[key.replace(".", "__")])

    def values(self):
        """{key: float} in native units."""
        with torch.no_grad():
            out = {k: float(self.native(k)) for k in KEYS}
        out["gate.threshold"] = float(self.gate_threshold_db)
        for b in range(1, 5):
            if abs(out[f"eq.bell{b}_gain"]) < EQ_SNAP_DB:
                out[f"eq.bell{b}_gain"] = 0.0
        return out

    def set_native(self, values):
        with torch.no_grad():
            for k, v in values.items():
                if k == "gate.threshold":
                    self.gate_threshold_db = float(v)
                elif k in _BY_KEY:
                    self.u[k.replace(".", "__")].copy_(torch.tensor(from_native(k, v), dtype=torch.float64))

    def clamp_(self):
        with torch.no_grad():
            for p in self.u.values():
                p.clamp_(0.0, 1.0)

    def forward(self, x, cache_mask=False):
        """x: [B, T] float64 hits at their recorded level -> the processed hits."""
        n = self.native
        y = x
        if self.gate_threshold_db > GATE_OFF_DB:
            mask = self._mask_cache if (cache_mask and self._mask_cache is not None) else \
                st.gate_open_mask(y, self.gate_threshold_db, st.GATE_HOLD_MS, st.GATE_HYST_DB, self.rate)
            self._mask_cache = mask
            y = st.gate(y, self.gate_threshold_db, n("gate.range"), n("gate.release"), self.rate, mask)
        freqs = [n(f"eq.bell{b}_freq") for b in range(1, 5)]
        gains = [n(f"eq.bell{b}_gain") for b in range(1, 5)]
        y = st.eq(y, freqs, gains, self.rate)
        y = st.transient(y, n("transient.attack"), n("transient.sustain"), self.rate)
        y = st.compressor(y, n("compressor.threshold"), n("compressor.ratio"), n("compressor.attack"),
                          n("compressor.release"), self.rate)
        return st.saturator(y, n("saturator.drive"), self.rate)


def chain_json(values, rate=48000, block=128):
    """The chain `neural-render chain` runs (the C++ truth of this twin); one stage per native, defaults left alone."""
    stages = []
    if values["gate.threshold"] > GATE_OFF_DB:
        stages.append({"processor": "gate", "params": {"mode": 0, "threshold": values["gate.threshold"],
                                                       "range": values["gate.range"], "release": values["gate.release"],
                                                       "attack": st.GATE_ATTACK_S * 1e3, "hold": st.GATE_HOLD_MS,
                                                       "hysteresis": st.GATE_HYST_DB}})
    eq = {"hpf_on": 0, "lpf_on": 0, "low_shelf_on": 0, "high_shelf_on": 0, "output": 0}
    for b in range(1, 5):
        eq[f"bell{b}_on"] = 1
        eq[f"bell{b}_freq"] = values[f"eq.bell{b}_freq"]
        eq[f"bell{b}_gain"] = values[f"eq.bell{b}_gain"]
        eq[f"bell{b}_q"] = st.BELL_Q
    stages.append({"processor": "eq", "params": eq})
    stages.append({"processor": "transient", "params": {"attack": values["transient.attack"],
                                                        "sustain": values["transient.sustain"], "speed": 1.0,
                                                        "gain": 0.0}})
    stages.append({"processor": "compressor", "params": {
        "threshold": values["compressor.threshold"], "ratio": values["compressor.ratio"],
        "knee": st.COMP_KNEE_DB, "attack": values["compressor.attack"], "release": values["compressor.release"],
        "makeup": 0.0, "auto_makeup": 0, "detector": 0, "sc_hpf_on": 0, "mix": 100.0}})
    stages.append({"processor": "saturator", "params": {"drive": values["saturator.drive"], "shape": 0, "mode": 0,
                                                        "tone": 0.0, "mix": 100.0, "output": 0.0, "quality": 3}})
    return json.dumps({"rate": rate, "block": block, "stages": stages})
