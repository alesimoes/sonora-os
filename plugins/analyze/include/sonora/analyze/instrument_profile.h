// SPDX-License-Identifier: GPL-3.0-or-later
//
// Instrument classes and their profiles (ADR-0309 §3, the generalisation
// ai.tone_match_drums asked for before this contract merged). A profile is
// data: which feature families run, their tolerances and weights, which
// native plugins a proposal may hold and which of their parameters the
// search may move. The core (features, renderer, search, report) reads a
// profile and never branches on the class.
//
// Guitar is ADR-0309's; Kick and Snare are ADR-0325's (drum_profiles.h).
// Offline only; allocates.
#pragma once

#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/analyze/tone_features.h"

namespace sonora::analyze {

enum class InstrumentClass { Guitar, Kick, Snare };

inline const char* instrument_class_name(InstrumentClass c) noexcept {
    switch (c) {
    case InstrumentClass::Guitar: return "guitar";
    case InstrumentClass::Kick: return "kick";
    case InstrumentClass::Snare: return "snare";
    }
    return "guitar";
}

inline bool parse_instrument_class(std::string_view s, InstrumentClass& out) noexcept {
    for (InstrumentClass c : {InstrumentClass::Guitar, InstrumentClass::Kick, InstrumentClass::Snare})
        if (s == instrument_class_name(c)) {
            out = c;
            return true;
        }
    return false;
}

// One searchable parameter, by the plugin's stable parameter id. The search
// works in [0, 1]; `log` maps it geometrically (min > 0), else linearly.
// `choices` > 1 marks a stepped choice parameter (min..max in whole steps):
// it is rounded, so a proposal never holds a value between two choices.
struct SearchParam {
    std::string plugin_id;
    std::string param_id;
    double min = 0.0;
    double max = 1.0;
    bool log = false;
    int choices = 0;
};

inline double denormalise(const SearchParam& p, double u) {
    u = u < 0.0 ? 0.0 : (u > 1.0 ? 1.0 : u);
    const double v = p.log ? p.min * std::pow(p.max / p.min, u) : p.min + (p.max - p.min) * u;
    return p.choices > 1 ? std::round(v) : v;
}

// A feature family's weight in the search cost (sum of weight *
// distance / tolerance over the profile's tolerances).
struct FamilyWeight {
    std::string family;
    double weight = 1.0;
};

struct InstrumentProfile {
    InstrumentClass cls = InstrumentClass::Guitar;
    std::vector<std::string> families;  // registry names, run in this order
    ToneTolerances tolerances;
    std::vector<FamilyWeight> weights;
    // The chain template, in signal order; a proposal holds a subsequence
    // of it (a slot is dropped when unavailable, e.g. amp with no capture).
    std::vector<std::string> chain_template;
    std::vector<SearchParam> params;

    bool allows_plugin(std::string_view id) const {
        for (const auto& p : chain_template)
            if (p == id) return true;
        return false;
    }
};

// ADR-0309 §3. Ranges are the processors' own descriptor ranges
// (plugins/native/<id>/src); the EQ ids are the native `eq`'s four bells
// (pre and post are two instances, told apart by position in the proposal).
// Output stays out: level is matched by loudness, never searched.
inline InstrumentProfile guitar_profile() {
    InstrumentProfile p;
    p.cls = InstrumentClass::Guitar;
    p.families = {"spectrum", "timbre", "harmonics", "dynamics", "fizz"};
    p.tolerances = guitar_tolerances();
    p.weights = {{"spectrum", 1.0}, {"timbre", 1.0}, {"harmonics", 1.5}, {"dynamics", 1.0}, {"fizz", 0.5}};
    // The second amp is the cabinet: head off (chain_proposal.h, cabinet_step).
    p.chain_template = {"eq", "saturator", "amp", "amp", "eq"};
    p.params = {
        {"saturator", "drive", 0.0, 36.0, false, 0},  {"saturator", "shape", 0.0, 2.0, false, 3},
        {"saturator", "mode", 0.0, 1.0, false, 2},    {"saturator", "focus", 500.0, 8000.0, true, 0},
        {"saturator", "tone", -12.0, 12.0, false, 0}, {"amp", "input", -24.0, 24.0, false, 0},
    };
    for (int b = 1; b <= 4; ++b) {
        const std::string n = "bell" + std::to_string(b);
        p.params.push_back({"eq", n + "_freq", 20.0, 20000.0, true, 0});
        p.params.push_back({"eq", n + "_gain", -24.0, 24.0, false, 0});
    }
    return p;
}

// The profile of `c`. Kick and Snare are ADR-0325's (drum_profiles.h); their
// extractors, hit selection and search are the tonematch-drum pass's, so the
// guitar pass refuses them itself (cmd_tonematch.cpp), never by a missing
// profile. Defined in src/drum/profile_registry.cpp, not here: the drum
// headers include this one, and an include back would make the result depend
// on which of them a file names first. `error` is set for a class a later ADR
// names before its profile exists.
bool instrument_profile(InstrumentClass c, InstrumentProfile& out, std::string& error);

}  // namespace sonora::analyze
