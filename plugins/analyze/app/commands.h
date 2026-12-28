// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze's subcommands (ADR-0066 §5). main.cpp owns the dispatch
// table and the signal handling; each pass owns its command in its own
// file (app/cmd_<pass>.cpp, or the stub until the pass lands).
//
// `args` are the words after the subcommand's name. `cancel` is set by
// SIGINT/SIGTERM and polled between blocks. Exit codes as ADR-0046:
// 0 report written, 1 the pass failed, 2 usage, 130 cancelled.
#pragma once

#include <atomic>
#include <string>
#include <vector>

namespace sonora::analyze::app {

using CommandFn = int (*)(const std::vector<std::string>& args, const std::atomic<bool>& cancel);

int run_mastering_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
int run_key_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
int run_timbre_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Reference-tone matching (ADR-0072).
int run_tone_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Vocal Balance whole-track analysis (ADR-0104); the subcommand is `vocal-balance`.
int run_vocal_balance_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Beats, onsets and a global tempo of one file (ADR-0114).
int run_beat_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Match a reference tone with native chain parameters (ADR-0309).
int run_tonematch_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Balance a mix with visible eq/multiband settings (ADR-0315).
int run_mixbalance_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Fit a neural model to a reference tone (ADR-0323, ADR-0324); `tonematch-neural`.
int run_tonematch_neural_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Master Assistant: loudness target and spectral balance on the Master (ADR-0318).
int run_master_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// The Master button of AS Mastering: the fourteen stages' settings with their reasons (ADR-0389); `master2`.
int run_master2_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Seat a vocal in the mix and render a harmony layer (ADR-0312/0313).
int run_vocalglue_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Fit Tone Match Drum (Shape, Timbre, Voice) to a kick or snare reference (ADR-0325, ADR-0326); `tonematch-drum`.
int run_tonematch_drum_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Offline source separation, a model or the classical fallback (ADR-0328); `separate`.
int run_separate_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Model manifest audit: `models --licences` (ADR-0328).
int run_models_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Offline training pairs (chain settings -> features) for the tone parameter predictor (ADR-0310); `render-batch`.
int run_render_batch_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// The predictor's ship gate, measured: the search with and without the warm start (ADR-0310 §7); `predictor-gate`.
int run_predictor_gate_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Reference mix analysis: separate, measure width/reverb/modulation per stem, fit our chain (ADR-0339); `reference-fx`.
int run_reference_fx_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Align every track of a session to a reference in time: offsets, cuts and joins (ADR-0353); `sync-tracks`.
int run_sync_tracks_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Rebuild a distorted guitar bus toward a reference: corrective EQ and parallel layers (ADR-0379); `guitar-rebuild`.
int run_guitar_rebuild_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Detect a distorted guitar's notes and render a clean plucked layer from them (ADR-0381); `guitar-layer`.
int run_guitar_layer_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Measurement reports, schema v1 (plan finisher.role_rack, A1): `measure`, `compare`, `role-profile`.
int run_measure_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
int run_compare_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
int run_role_profile_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Learn as a tool step: role stems + manifest -> learn_* values per insert (plan finisher.role_rack, L1); `finisher-learn`.
int run_finisher_learn_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);
// Kits for AS Drum Trigger, from WAV hits or cut out of a song (ADR-0400); `drum-kit`.
int run_drum_kit_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel);

}  // namespace sonora::analyze::app
