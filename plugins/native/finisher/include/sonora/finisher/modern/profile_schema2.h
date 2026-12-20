// SPDX-License-Identifier: GPL-3.0-or-later
//
// Profile data schema 2, the Modern tonal rules (ADR-0356 sections 11 and
// 14; plan finisher.role_rack C3 and A.9). A schema-2 profile carries a
// `modern` block:
//
//   "modern": {
//     "low_boost_max_db": 13.0,        // cap on the summed boosts under 60 Hz
//     "hpf_hz": 25.0,                  // the tonal stage's high-pass, 0 = none
//     "cut": [{"lo_hz": 20, "hi_hz": 32}],   // bands stored as corners, never gains
//     "taste": [{"kind": "notch", "hz": 3160, "gain_db": -10.7, "q": 18,
//                "origin": "recording", "lane": "taste_1"}]   // lane optional
//   }
//
// The rules (each error names the rule):
//   - at most kMaxTaste taste entries, each `generic` or `recording`;
//   - no gain above 0 dB inside a `cut` band, target point or taste entry;
//   - a boost under 60 Hz needs `hpf_hz` > 0 and at or below half its
//     frequency (the Classic engine keeps section 9's ban; this is Modern's
//     measured replacement);
//   - the boosts under 60 Hz sum to at most `low_boost_max_db`.
// Schema-1 files stay valid: they have no `modern` block. Control threads.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "sonora/json/json.h"

namespace sonora::finisher::modern {

inline constexpr int kProfileSchema2 = 2;
inline constexpr std::size_t kMaxTaste = 12;
// Under this, a boost is "sub" (ADR-0356 section 9's line, kept).
inline constexpr double kSubHz = 60.0;

enum class BandKind { Bell, Notch, LowShelf, HighShelf };
// generic: role knowledge, always applied. recording: belongs to the
// source; on another song Learn re-measures it before offering it.
enum class TasteOrigin { Generic, Recording };

struct TasteEntry {
    BandKind kind = BandKind::Bell;
    double hz = 1000.0;
    double gain_db = 0.0;
    double q = 1.0;
    TasteOrigin origin = TasteOrigin::Generic;
    std::string lane;  // automation lane id, empty for none
};

struct CutBand {
    double lo_hz = 0.0;
    double hi_hz = 0.0;
};

struct TargetPoint {
    double hz = 0.0;
    double gain_db = 0.0;
};

struct ModernTonal {
    double low_boost_max_db = 0.0;
    double hpf_hz = 0.0;
    std::vector<CutBand> cut;
    std::vector<TasteEntry> taste;
    // The profile's target as (hz, dB) points, filled by the caller from
    // the schema-1 `target` block: the cut rule reads both.
    std::vector<TargetPoint> target;
};

// Reads a `modern` block (strict: unknown, missing or mistyped keys fail
// with the key's name). Does not validate the rules; validate() does.
bool parse_modern_block(const json::Value& block, ModernTonal& out, std::string& error);

bool validate(const ModernTonal& t, std::string& error);

}  // namespace sonora::finisher::modern
