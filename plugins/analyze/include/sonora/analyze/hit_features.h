// SPDX-License-Identifier: GPL-3.0-or-later
//
// Drum hits (ADR-0325 §1): the analysis unit of kick and snare. Where guitar
// measures sustained notes, a drum is measured on the average of its N
// cleanest hits: onset -> window (kick 400 ms, snare 300 ms) -> a hit is
// clean when no other onset, cymbal crash or bass-note onset falls in its
// window -> the clean ones are loudness-normalised and averaged (N default
// 8, at least 4, else "too few clean hits" and exit 1).
//
// The HitMap is also the window's hit strip: every detected hit with
// whether it was used and, if not, why (shown verbatim). The owner can
// exclude a hit by hand (reason "excluded by you").
//
//   {"schema": 1, "class": "kick", "window_ms": 400.0,
//    "hits": [{"onset_s": 12.031, "peak_db": -6.2, "used": true},
//             {"onset_s": 12.512, "peak_db": -9.0, "used": false,
//              "reason": "cymbal crash in the window"}]}
//
// Offline only (sonora-analyze); allocates; never on an audio thread.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/analyze/instrument_profile.h"

namespace sonora::analyze {

constexpr int kHitMapSchema = 1;
constexpr int kMinCleanHits = 4;
constexpr int kDefaultCleanHits = 8;

inline float hit_window_ms(InstrumentClass c) noexcept { return c == InstrumentClass::Snare ? 300.0f : 400.0f; }

struct Hit {
    float onset_s = 0.0f;   // in the file, not the region (float: exact JSON round trip)
    float peak_db = 0.0f;   // dBFS of the hit's peak
    bool used = false;
    std::string reason;     // why not used; empty when used
};

struct HitMap {
    InstrumentClass cls = InstrumentClass::Kick;
    float window_ms = 400.0f;
    std::vector<Hit> hits;  // onset order

    int used() const {
        int n = 0;
        for (const Hit& h : hits) n += h.used ? 1 : 0;
        return n;
    }
};

// Strict JSON: schema, class kick|snare, onsets strictly increasing, a
// reason on every unused hit and none on a used one, finite numbers.
std::string format_hit_map(const HitMap& m);
std::vector<std::string> parse_hit_map(std::string_view text, HitMap& out);

// The seam the drum pass uses (slice D1c implements it: HPSS or ML stems ->
// piece -> onset -> clean test). Mono 48 kHz samples of the region.
class HitExtractor {
public:
    virtual ~HitExtractor() = default;
    // false with `error` when the input cannot be analysed (empty, class
    // Guitar); too few clean hits is NOT an error here: the map says so and
    // the caller decides (has_enough_hits).
    virtual bool extract(const float* mono, std::size_t frames, double region_start_s, InstrumentClass cls,
                         HitMap& out, std::string& error) = 0;
};

inline bool has_enough_hits(const HitMap& m) { return m.used() >= kMinCleanHits; }

}  // namespace sonora::analyze
