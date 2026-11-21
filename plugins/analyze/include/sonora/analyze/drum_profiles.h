// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kick and snare InstrumentProfiles (ADR-0325 §1): data, as the guitar
// one is. They are the native-chain baseline's search space and the Shape
// stage's warm start (ADR-0326 §2): gate -> eq (pre) -> transient ->
// compressor -> saturator -> eq (post), ranges from the natives' own
// descriptors (plugins/native/<id>/src).
//
// instrument_profile() still refuses kick and snare: the drum extractors,
// hit selection and renderer allow-list are slice PR-B' / D1, and a profile
// without them would search on guitar measures. The data is final here so
// the trainer, the window and the tests build against it now.
// Offline only; allocates.
#pragma once

#include <string>

#include "sonora/analyze/drum_features.h"
#include "sonora/analyze/instrument_profile.h"

namespace sonora::analyze {

namespace drum_detail {

inline void add_eq(std::vector<SearchParam>& params) {
    for (int b = 1; b <= 4; ++b) {
        const std::string n = "bell" + std::to_string(b);
        params.push_back({"eq", n + "_freq", 20.0, 20000.0, true, 0});
        params.push_back({"eq", n + "_gain", -24.0, 24.0, false, 0});
    }
}

inline InstrumentProfile drum_profile(InstrumentClass c) {
    InstrumentProfile p;
    p.cls = c;
    p.families = drum_families(c);
    p.tolerances = drum_tolerances(c);
    // Body and spectrum carry the identity of a drum; attack its feel.
    p.weights = {{"attack", 1.5}, {"body", 1.5}, {"sub", 1.0},          {"click_wires", 1.0},
                 {"ring", 0.75},  {"decay", 1.0}, {"hit_spectrum", 1.5}, {"saturation", 1.0}};
    p.chain_template = {"gate", "eq", "transient", "compressor", "saturator", "eq"};
    p.params = {
        {"gate", "threshold", -80.0, 0.0, false, 0},      {"gate", "range", -80.0, 0.0, false, 0},
        {"gate", "attack", 0.01, 100.0, true, 0},         {"gate", "hold", 0.0, 2000.0, false, 0},
        {"gate", "release", 1.0, 5000.0, true, 0},        {"transient", "attack", -15.0, 15.0, false, 0},
        {"transient", "sustain", -15.0, 15.0, false, 0},  {"compressor", "threshold", -60.0, 0.0, false, 0},
        {"compressor", "ratio", 1.0, 20.0, true, 0},      {"compressor", "attack", 0.05, 300.0, true, 0},
        {"compressor", "release", 5.0, 3000.0, true, 0},  {"saturator", "drive", 0.0, 36.0, false, 0},
        {"saturator", "mode", 0.0, 1.0, false, 2},
    };
    add_eq(p.params);
    return p;
}

}  // namespace drum_detail

inline InstrumentProfile kick_profile() { return drum_detail::drum_profile(InstrumentClass::Kick); }
inline InstrumentProfile snare_profile() { return drum_detail::drum_profile(InstrumentClass::Snare); }

}  // namespace sonora::analyze
