// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kit stage of the Sync Tracks pipeline (design 18.7): with "Align
// drums" on, (1) the kit is analysed and planned, (2) its heads move by
// arithmetic, t' = t + d(t), and (3) the v1 pipeline runs unchanged for
// every other unit against those heads. With it off, run_sync never
// reaches this file and every report is v1's byte for byte (D16).
//
// The kit is one unit (one UnitSpec holding every kit track), so its mics
// get the same cuts and shifts (18.1, I2). The drum analysis is injected
// (`KitStageSettings::analyse`), so tests hand a known grid and the product
// hands the Phase 2 drum analysis (kit_input.h).
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "synctracks/matching.h"
#include "synctracks/phase2/kit_types.h"

namespace sonora::analyze::synctracks {

struct UnitSpec;

// Fills `in` (all but `onsets`, which the stage sets to the kit unit's
// pooled onsets before the call) from the kit unit's mics. False with
// `error` when there is no usable analysis.
using KitAnalysis = std::function<bool(const UnitSpec& kit, const Members& mics, const std::vector<Onset>& onsets,
                                       KitInput& in, std::string& error)>;

struct KitStageSettings {
    bool align = false;                 // "Align drums", off by default
    KitPreset preset = KitPreset::minimal;
    double tolerance_ms = 5.0;
    double scan_ms = 50.0;
    std::vector<std::uint64_t> kit_ids;  // the kit's tracks; the unit holding them is the kit
    // Each kit track's own name, for the reference search's drum scan
    // (kit_view.h); a track missing here reads "<kit unit> #k".
    std::vector<std::pair<std::uint64_t, std::string>> track_names;
    KitAnalysis analyse;
};

struct KitStageResult {
    bool ran = false;          // the kit was planned and its heads are the targets
    std::size_t unit = SIZE_MAX;
    std::string refusal;       // why the kit was left alone (the window shows it held)
    KitInput input;
    KitPlan plan;
};

// The unit holding every kit track; units.size() when the kit is empty or
// split over several units (refused: one cut must serve every mic).
std::size_t kit_unit_of(const std::vector<UnitSpec>& units, const std::vector<std::uint64_t>& kit_ids);

// The refusal of D13, or "" when the kit may be planned.
std::string kit_refusal(const UnitSpec& kit, const KitInput& in);

// Steps (1) and (2): analyse and plan the kit on its mics; on success the
// moved heads replace `targets`. On a refusal the kit is left alone, the
// result says why and `targets` is untouched.
void run_kit_stage(const KitStageSettings& set, double rate, const UnitSpec& kit, std::size_t unit, const Members& mics,
                   const std::vector<Onset>& onsets, std::vector<Target>& targets, KitStageResult& out);

}  // namespace sonora::analyze::synctracks
