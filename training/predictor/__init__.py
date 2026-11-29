# SPDX-License-Identifier: GPL-3.0-or-later
"""Trainer of the tone parameter predictor (ADR-0310, plan ai.tone_match_predictor).

A small MLP that reads the features of a reference region and proposes the
chain parameters the tone search starts from. The data is synthetic and ours:
seeded clips rendered through Sonora's own native chain by
`sonora-analyze render-batch` and measured by Sonora's own analysers.
schema.md is the contract shared with the C++ runtime.
"""
