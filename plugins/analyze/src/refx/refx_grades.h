// SPDX-License-Identifier: GPL-3.0-or-later
//
// How a measured gap becomes a grade, and what caps it (ADR-0339 §3, plan
// ai.reference_fx_analysis §5.1 and §5.3): Matched when every term is inside
// its §7 tolerance, Approximate inside twice that, else Not reached; a stem
// that still holds the other stems (leak_db > -12) is capped at Approximate,
// and for a time-based effect (reverb, delay, modulation) at Not reached when
// leak_db > -6. The grades never overclaim: a cap only lowers. Offline.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "refx_slot.h"
#include "refx_signal.h"
#include "sonora/analyze/refx_report.h"

namespace sonora::analyze::refx {

inline bool time_based(RefxKind k) {
    return k == RefxKind::Reverb || k == RefxKind::Delay || k == RefxKind::Modulation;
}

// The worst term decides: one far-off number is not averaged away.
inline RefxGrade grade_for(const std::vector<Term>& terms) {
    if (terms.empty()) return RefxGrade::NotReached;
    double worst = 0.0;
    for (const Term& t : terms) worst = std::max(worst, t.distance);
    if (!(worst <= 2.0)) return RefxGrade::NotReached;  // also catches NaN
    return worst <= 1.0 ? RefxGrade::Matched : RefxGrade::Approximate;
}

// Higher enum value = worse (Exact, Matched, Approximate, NotReached).
inline RefxGrade worse(RefxGrade a, RefxGrade b) { return static_cast<int>(a) >= static_cast<int>(b) ? a : b; }

inline RefxGrade cap_for_leak(RefxGrade g, RefxKind kind, double leak_db) {
    if (leak_db > kLeakTimeBasedDb && time_based(kind)) return RefxGrade::NotReached;
    if (leak_db > kLeakApproxDb) return worse(g, RefxGrade::Approximate);
    return g;
}

// The root mean square of the distances: 0 is a perfect match, 1 sits on the
// tolerance. A render that gives no measurement at all costs `kNoMeasure`.
constexpr double kNoMeasure = 10.0;

inline double cost_of(const std::vector<Term>& terms) {
    if (terms.empty()) return kNoMeasure;
    double s = 0.0;
    for (const Term& t : terms) s += t.distance * t.distance;
    return std::sqrt(s / double(terms.size()));
}

}  // namespace sonora::analyze::refx
