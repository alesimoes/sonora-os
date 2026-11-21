# SPDX-License-Identifier: GPL-3.0-or-later
"""Progress lines, cancel and the hard time budget (ADR-0323 section 5).

One JSON object per stdout line, schema `sonora.tonematch.progress/1`, the
keys plugins/analyze's `parse_progress_line` reads: phase, step,
total_steps, [loss], eta_s, scores, beats_baseline. Everything else the
trainer has to say goes to stderr, so a window parsing stdout never meets a
line it cannot read.

SIGTERM (or SIGINT) is cancel: it sets a flag the loops poll between steps;
the trainer then stops and keeps the best checkpoint only if it beats the
baseline. The budget is a deadline on the same polling, so "stopped at
budget" and "cancelled" end the same way and differ only in the report's
`stop` word.
"""
import json
import math
import signal
import sys
import time

SCHEMA = "sonora.tonematch.progress/1"
PHASES = ("baseline", "warm_start", "fitting", "verifying")


class Control:
    """Cancel flag plus deadline. `clock` is injected so tests need no wall-clock wait."""

    def __init__(self, budget_s=None, clock=time.monotonic):
        self._clock = clock
        self._t0 = clock()
        self.budget_s = budget_s
        self.cancelled = False

    def install_signals(self):
        def handler(_signum, _frame):
            self.cancelled = True
        signal.signal(signal.SIGTERM, handler)
        signal.signal(signal.SIGINT, handler)

    def elapsed(self):
        return self._clock() - self._t0

    def over_budget(self):
        return self.budget_s is not None and self.elapsed() >= self.budget_s

    def stop_reason(self):
        """"cancelled", "budget" or None; cancel wins, it is the operator's word."""
        if self.cancelled:
            return "cancelled"
        if self.over_budget():
            return "budget"
        return None


class Progress:
    def __init__(self, out=None, control=None, clock=time.monotonic):
        self._out = out if out is not None else sys.stdout
        self._clock = clock
        self._phase_start = {}
        self.control = control

    def emit(self, phase, step, total_steps, loss=None, scores=None, beats_baseline=False):
        if phase not in PHASES:
            raise ValueError(f"unknown phase {phase!r}")
        t0 = self._phase_start.setdefault(phase, self._clock())
        done = max(0, int(step))
        total = max(int(total_steps), done)
        elapsed = self._clock() - t0
        eta = elapsed * (total - done) / done if done > 0 else 0.0
        if self.control is not None and self.control.budget_s is not None:
            eta = min(eta, max(0.0, self.control.budget_s - self.control.elapsed()))
        line = {"schema": SCHEMA, "phase": phase, "step": done, "total_steps": total}
        if loss is not None and math.isfinite(loss):
            line["loss"] = round(float(loss), 6)
        line["eta_s"] = round(float(eta), 1)
        line["scores"] = {k: round(float(v), 4) for k, v in (scores or {}).items() if math.isfinite(v)}
        line["beats_baseline"] = bool(beats_baseline)
        print(json.dumps(line, separators=(",", ":")), file=self._out, flush=True)

    def note(self, text):
        print(text, file=sys.stderr, flush=True)
