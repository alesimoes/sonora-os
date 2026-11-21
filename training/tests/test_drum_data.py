# SPDX-License-Identifier: GPL-3.0-or-later
"""The seeded generator, the hit map and the cutting of aligned hits (ADR-0325 §1)."""
import json

import numpy as np
import pytest

from drumtone import gen, hits
from drumtone.common import RATE, hit_samples, pre_samples


def test_the_generator_is_seeded_and_laid_out_like_every_reader_expects():
    a = gen.render_hits("kick", gen.default_voice("kick"), 3, seed=7)
    b = gen.render_hits("kick", gen.default_voice("kick"), 3, seed=7)
    c = gen.render_hits("kick", gen.default_voice("kick"), 3, seed=8)
    assert np.array_equal(a, b) and not np.array_equal(a, c)
    assert a.shape == (3, hit_samples("kick"))
    assert np.all(a[:, :pre_samples()] == 0.0)                       # the lead-in is silence
    assert np.max(np.abs(a)) < 1.0 and np.all(np.isfinite(a))
    snare = gen.render_hits("snare", gen.default_voice("snare"), 2, seed=1)
    assert snare.shape == (2, hit_samples("snare")) and hit_samples("snare") < hit_samples("kick")


def test_velocity_changes_level_and_brightness():
    soft = gen.render_hits("snare", gen.default_voice("snare"), 1, seed=3, vel_range=(0.3, 0.3))[0]
    hard = gen.render_hits("snare", gen.default_voice("snare"), 1, seed=3, vel_range=(1.0, 1.0))[0]
    assert np.max(np.abs(hard)) > 2.0 * np.max(np.abs(soft))
    hi = lambda x: np.sum(np.abs(np.fft.rfft(x)[int(0.4 * len(x) / 2):]) ** 2) / np.sum(np.abs(np.fft.rfft(x)) ** 2)
    assert hi(hard) > hi(soft)   # harder = brighter, as on a real drum


def test_hit_map_parse_and_refusals():
    good = gen.hit_map("kick", [0.5, 1.5, 2.5])
    assert len(hits.parse_hit_map(json.dumps(good))["hits"]) == 3
    bad = [
        ({**good, "schema": 2}, "schema"),
        ({**good, "class": "guitar"}, "class"),
        ({**good, "extra": 1}, "unknown key"),
        ({**good, "hits": [{"onset_s": 1.0, "peak_db": 0, "used": True}, {"onset_s": 0.5, "peak_db": 0, "used": True}]},
         "increase"),
        ({**good, "hits": [{"onset_s": 1.0, "peak_db": 0, "used": False}]}, "reason"),
        ({**good, "hits": [{"onset_s": 1.0, "peak_db": 0, "used": True, "reason": "x"}]}, "reason"),
    ]
    for doc, word in bad:
        with pytest.raises(hits.HitMapError, match=word):
            hits.parse_hit_map(json.dumps(doc))
    with pytest.raises(hits.HitMapError, match="not JSON"):
        hits.parse_hit_map("{")


def test_cut_hits_realigns_a_wrong_mapped_onset_and_skips_unused_hits():
    raw = gen.render_hits("kick", gen.default_voice("kick"), 4, seed=2)
    track, onsets = gen.to_track(raw)
    doc = gen.hit_map("kick", [o + 0.004 for o in onsets])          # the analysis is 4 ms late
    doc["hits"][1].update(used=False, reason="cymbal crash in the window")
    cut = hits.cut_hits(track, doc, "kick")
    assert cut.shape[0] == 3                                         # the unused hit is not cut
    pre = pre_samples()
    first = int(np.argmax(np.abs(cut[0]) > 0.1 * np.max(np.abs(cut[0]))))
    assert abs(first - pre) <= int(0.0005 * RATE)                    # onset back at the pre-roll, within 0.5 ms
    with pytest.raises(hits.HitMapError, match="snare"):
        hits.cut_hits(track, doc, "snare")


def test_split_holds_out_a_fifth_deterministically():
    train, held = hits.split_hits(10)
    assert held == [4, 9] and train == [0, 1, 2, 3, 5, 6, 7, 8]
    assert hits.split_hits(4) == ([0, 1, 2, 3], [])                  # too few to hold any out: the caller says so
