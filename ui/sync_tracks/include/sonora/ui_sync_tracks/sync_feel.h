// SPDX-License-Identifier: GPL-3.0-or-later
//
// How hard Sync Tracks corrects: a tolerance (notes off by less are left
// alone) and a strength (the share of the error removed). Three named
// presets; any other pair is "custom". Natural is the default (owner,
// 2026-12-01, ADR-0353 amendments).
#pragma once

#include <cmath>
#include <string>

namespace sonora::ui_sync_tracks {

struct SyncFeel {
    double tolerance_ms = 5.0;  // 0..30
    double strength = 1.0;      // 0..1 (v1: Natural aligns a note to the head)
    // Advanced, outside the presets (design 6.8): the per-note scan around
    // each head, and the whole-track constant lag span.
    double scan_ms = 80.0;      // 20..150 (owner, 2026-12-02: 50 missed loose playing)
    double max_lag_ms = 120.0;  // 20..120
};

inline bool sync_feel_preset(const std::string& name, SyncFeel& out) {
    // A preset sets tolerance and strength only; the scan spans are kept.
    double tol = 0.0, str = 0.0;
    if (name == "tight") tol = 1.5, str = 1.0;
    else if (name == "natural") tol = 5.0, str = 1.0;
    else if (name == "loose") tol = 10.0, str = 0.5;
    else return false;
    out.tolerance_ms = tol;
    out.strength = str;
    return true;
}

inline SyncFeel sync_feel_clamped(SyncFeel f) {
    f.tolerance_ms = std::fmin(30.0, std::fmax(0.0, f.tolerance_ms));
    f.strength = std::fmin(1.0, std::fmax(0.0, f.strength));
    f.scan_ms = std::fmin(150.0, std::fmax(20.0, f.scan_ms));
    f.max_lag_ms = std::fmin(120.0, std::fmax(20.0, f.max_lag_ms));
    return f;
}

inline std::string sync_feel_name(const SyncFeel& f) {
    for (const char* n : {"tight", "natural", "loose"}) {
        SyncFeel p;
        sync_feel_preset(n, p);
        if (std::fabs(p.tolerance_ms - f.tolerance_ms) < 0.05 && std::fabs(p.strength - f.strength) < 0.005) return n;
    }
    return "custom";
}

// One line, in the operator's words, for the caption under the choice.
inline std::string sync_feel_caption(const SyncFeel& f) {
    const std::string name = sync_feel_name(f);
    const long tol10 = std::lround(f.tolerance_ms * 10.0);
    const std::string tol = std::to_string(tol10 / 10) + (tol10 % 10 ? "." + std::to_string(tol10 % 10) : "");
    const std::string pct = std::to_string(std::lround(f.strength * 100.0));
    std::string lead = name == "tight"     ? "Tight: "
                       : name == "natural" ? "Natural: "
                       : name == "loose"   ? "Loose: "
                                           : "Custom: ";
    return lead + "corrects only notes off by more than " + tol + " ms and removes " + pct + " % of the error.";
}

}  // namespace sonora::ui_sync_tracks
