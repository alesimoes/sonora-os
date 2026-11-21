# SPDX-License-Identifier: GPL-3.0-or-later
"""Constants and small helpers shared by the drum trainer."""
import math
import signal

RATE = 48000
PRE_MS = 5.0                                 # silence kept before a hit's onset
WINDOW_MS = {"kick": 400.0, "snare": 300.0}  # ADR-0325 §1 (hit_features.h)
CLASSES = ("kick", "snare")


def hit_samples(cls, rate=RATE):
    """Samples of one hit window: the pre-roll plus the class window."""
    return int(round((PRE_MS + WINDOW_MS[cls]) * 1e-3 * rate))


def pre_samples(rate=RATE):
    return int(round(PRE_MS * 1e-3 * rate))


def db_to_gain(db):
    return 10.0 ** (db / 20.0)


def gain_to_db(g, floor=-400.0):
    return max(floor, 20.0 * math.log10(g)) if g > 0.0 else floor


class Cancel:
    """SIGTERM sets a flag the loops poll; the trainer then writes what it has and exits 130."""

    def __init__(self):
        self.requested = False

    def install(self):
        signal.signal(signal.SIGTERM, self._handler)
        signal.signal(signal.SIGINT, self._handler)
        return self

    def _handler(self, *_):
        self.requested = True
