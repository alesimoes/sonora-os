// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/kit_rules.h"

#include <algorithm>
#include <cmath>

#include "synctracks/phase2/kit_gesture.h"

namespace sonora::analyze::synctracks {

namespace {

double frames_of(double ms, double rate) { return ms * rate / 1000.0; }

// Minimal's move: to the edge of "in time", the smallest shift that makes
// the hit right by the owner's definition. Zero when already inside it.
std::int64_t edge_shift(double e, double tol) {
    if (std::fabs(e) <= tol) return 0;
    const double target = e > 0.0 ? tol : -tol;
    return std::int64_t(std::llround(target - e));
}

double scatter_of(const KitInput& in, const KitHit& h) {
    return h.window >= 0 && std::size_t(h.window) < in.windows.size() ? in.windows[std::size_t(h.window)].scatter : 0.0;
}

bool movable(KitWhy w) { return w == KitWhy::kept || w == KitWhy::far || w == KitWhy::preset; }

}  // namespace

const char* kit_preset_name(KitPreset p) {
    switch (p) {
    case KitPreset::natural: return "natural";
    case KitPreset::tight: return "tight";
    case KitPreset::minimal: break;
    }
    return "minimal";
}

const char* kit_why_name(KitWhy w) {
    switch (w) {
    case KitWhy::far: return "far";
    case KitWhy::runover: return "runover";
    case KitWhy::preset: return "preset";
    case KitWhy::unscanned: return "unscanned";
    case KitWhy::unusable: return "unusable window";
    case KitWhy::too_close: return "too close to separate";
    case KitWhy::dropped: return "dropped by the plan check";
    case KitWhy::no_join: return "no clean join";
    case KitWhy::kept: break;
    }
    return "kept";
}

void kit_errors(const KitInput& in, const KitSettings& s, KitPlan& plan) {
    const std::size_t n = in.hits.size();
    plan.shift.assign(n, 0);
    plan.error.assign(n, 0.0);
    plan.why.assign(n, KitWhy::kept);
    const double scan_max = frames_of(s.scan_ms, s.rate);
    for (std::size_t i = 0; i < n; ++i) {
        const KitHit& h = in.hits[i];
        plan.error[i] = h.at - h.grid;
        const double scan = h.spacing > 0.0 ? std::min(scan_max, 0.45 * h.spacing) : scan_max;
        const bool in_window = h.window >= 0 && std::size_t(h.window) < in.windows.size();
        if (!in_window || !in.windows[std::size_t(h.window)].usable) plan.why[i] = KitWhy::unusable;
        else if (std::fabs(plan.error[i]) > scan) plan.why[i] = KitWhy::unscanned;
    }
}

std::int64_t kit_rule_shift(double e, double scatter, KitPreset preset, const KitSettings& s) {
    const double tol = frames_of(s.tolerance_ms, s.rate);
    if (!(std::fabs(e) > tol)) return 0;
    switch (preset) {
    case KitPreset::natural: return std::int64_t(std::llround(-s.natural_share * e));
    case KitPreset::tight: return std::int64_t(std::llround(-e));
    case KitPreset::minimal: break;
    }
    const double far = std::max(frames_of(s.far_ms, s.rate), s.far_sigma * scatter);
    return std::fabs(e) > far ? edge_shift(e, tol) : 0;
}

bool kit_too_close(const KitInput& in, const KitRunOver& r, const KitSettings& s) {
    if (r.first >= in.hits.size() || r.second >= in.hits.size()) return false;
    const std::size_t a = in.hits[r.first].onset, b = in.hits[r.second].onset;
    if (a >= in.onsets.size() || b >= in.onsets.size()) return false;
    return in.onsets[b].start - in.onsets[a].end < frames_of(s.too_close_ms, s.rate);
}

void kit_rule_shifts(const KitInput& in, const KitSettings& s, KitPlan& plan) {
    const double tol = frames_of(s.tolerance_ms, s.rate);
    for (std::size_t i = 0; i < in.hits.size(); ++i) {
        if (plan.why[i] != KitWhy::kept || in.hits[i].ghost) continue;
        const std::int64_t d = kit_rule_shift(plan.error[i], scatter_of(in, in.hits[i]), s.preset, s);
        if (d == 0) continue;
        plan.shift[i] = d;
        plan.why[i] = s.preset == KitPreset::minimal ? KitWhy::far : KitWhy::preset;
    }
    for (const KitRunOver& r : in.runovers) {
        if (r.first >= in.hits.size() || r.second >= in.hits.size()) continue;
        if (kit_same_gesture(in, r.first, r.second)) continue;  // one stroke: no cut falls inside it
        const std::size_t pair[2] = {r.first, r.second};
        if (kit_too_close(in, r, s)) {
            for (std::size_t h : pair) plan.shift[h] = 0, plan.why[h] = KitWhy::too_close;
            continue;
        }
        const double ea = std::fabs(plan.error[r.first]), eb = std::fabs(plan.error[r.second]);
        const std::size_t further = eb >= ea ? r.second : r.first;
        for (std::size_t h : pair) {
            if (!movable(plan.why[h])) continue;
            const bool out = std::fabs(plan.error[h]) > tol;
            if (h != further && !out) continue;
            // Natural and Tight already move every hit out of tolerance by
            // their own rule; the run-over only adds Minimal's edge move.
            if (plan.shift[h] != 0 && s.preset != KitPreset::minimal) continue;
            const std::int64_t d = edge_shift(plan.error[h], tol);
            if (d == 0) continue;
            plan.shift[h] = d;
            plan.why[h] = KitWhy::runover;
        }
    }
}

}  // namespace sonora::analyze::synctracks
