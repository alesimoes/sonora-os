// SPDX-License-Identifier: GPL-3.0-or-later
//
// A slot is one effect of OUR chain that the analysis-by-synthesis search can
// fit (ADR-0339 §3, plan ai.reference_fx_analysis §5.3): which processor, which
// of its parameters move, what the classical descriptors say about a render of
// it, and how far a render is from the reference's measurement, in units of
// the plan's §7 tolerance (1 = Matched's edge, 2 = Approximate's edge).
// Offline only; allocates.
#pragma once

#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "sonora/analyze/refx_pipeline.h"

namespace sonora::analyze::refx {

// One searched parameter, in the processor's own units. `log` maps the
// search's [0, 1] axis logarithmically (decay times, rates), like the
// processor's own taper.
struct ParamSpec {
    const char* id;
    double lo;
    double hi;
    bool log;
};

inline double clamp_to(const ParamSpec& s, double v) { return v < s.lo ? s.lo : (v > s.hi ? s.hi : v); }

inline double to_value(const ParamSpec& s, double x) {
    x = x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x);
    return s.log ? s.lo * std::pow(s.hi / s.lo, x) : s.lo + (s.hi - s.lo) * x;
}

inline double to_unit(const ParamSpec& s, double v) {
    v = clamp_to(s, v);
    return s.log ? std::log(v / s.lo) / std::log(s.hi / s.lo) : (v - s.lo) / (s.hi - s.lo);
}

// One compared number: the reference's, ours, and the gap in tolerances.
struct Term {
    std::string name;
    double target = 0.0;
    double got = 0.0;
    double distance = 0.0;  // >= 0, 1 = the §7 tolerance
};

inline const RefxParam* find_param(const RefxEffect& e, const char* id) {
    for (const auto& p : e.params)
        if (p.id == id) return &p;
    return nullptr;
}

inline double param_or(const RefxEffect& e, const char* id, double fallback) {
    const RefxParam* p = find_param(e, id);
    return p && std::isfinite(p->value) ? p->value : fallback;
}

class Slot {
public:
    virtual ~Slot() = default;
    virtual RefxKind kind() const = 0;
    virtual const char* plugin_id() const = 0;
    virtual const std::vector<ParamSpec>& specs() const = 0;
    // Parameters that do not move. `measuring`: the settings of the render the
    // descriptors read (a wet-only reverb, as an impulse response is measured);
    // else the settings the chain step carries (inside the `ai.mix_space`
    // hard limits: wet at least 10 dB under the dry, return low cut at 150 Hz).
    virtual std::vector<RefxParam> fixed(bool measuring) const = 0;
    // Values in spec order that the reference's descriptors suggest.
    virtual std::vector<double> start(const RefxEffect& target) const = 0;
    // The role-neutral test signal when the session has no dry track.
    virtual RefxStereo neutral_source(double rate, long long seed) const = 0;
    // Distances between the reference's measurement and a render's. False
    // when the reference holds nothing this slot can compare.
    virtual bool compare(const RefxEffect& target, const RefxEffect& got, std::vector<Term>& out) const = 0;
    // What a failed match lacks, for `unreached` ("no plate algorithm ...").
    virtual const char* limit() const = 0;
};

// The slots in chain order: modulation, width, reverb.
std::vector<std::unique_ptr<Slot>> make_slots();

}  // namespace sonora::analyze::refx
