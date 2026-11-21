# SPDX-License-Identifier: GPL-3.0-or-later
"""Progress lines: one JSON object per stdout line, the schema of ADR-0323 §5 (tonematch_neural.h).

  {"schema": "sonora.tonematch.progress/1", "phase": "shape", "step": 12, "total_steps": 80,
   "loss": 0.21, "eta_s": 31.0, "scores": {...}, "beats_baseline": true}

Phases for a drum fit (ADR-0325 §5): baseline, shape, timbre, [voice], verifying.
`loss` is absent in baseline (a search, not a descent). ETA is the time so far
per step times the steps left in this phase.
"""
import json
import sys
import time

SCHEMA = "sonora.tonematch.progress/1"
PHASES = ("baseline", "shape", "timbre", "voice", "verifying")


class Progress:
    def __init__(self, stream=None):
        self.stream = stream or sys.stdout
        self.phase = None
        self.t0 = time.time()

    def start(self, phase):
        assert phase in PHASES, phase
        self.phase = phase
        self.t0 = time.time()

    def emit(self, step, total, loss=None, scores=None, beats_baseline=False):
        done = max(1, step)
        eta = (time.time() - self.t0) / done * max(0, total - step)
        line = {"schema": SCHEMA, "phase": self.phase, "step": int(step), "total_steps": int(max(total, step)),
                "eta_s": round(eta, 2), "scores": {k: round(float(v), 4) for k, v in (scores or {}).items()},
                "beats_baseline": bool(beats_baseline)}
        if loss is not None and self.phase != "baseline":
            line["loss"] = round(float(loss), 6)
        self.stream.write(json.dumps(line, separators=(",", ":")) + "\n")
        self.stream.flush()

    def callback(self, scores_fn=None, beats_fn=None):
        """A fit's progress(step, total, loss) hook."""
        def cb(step, total, loss):
            self.emit(step, total, loss, scores_fn() if scores_fn else None, beats_fn(loss) if beats_fn else False)
        return cb
