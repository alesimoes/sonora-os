// SPDX-License-Identifier: GPL-3.0-or-later
//
// The built-in high-pass and low-pass of an audio track's strip
// (ADR-0371). A strip setting like the fader: saved, carried in SetMix,
// not undone (ADR-0009 §3). Both start out, so a track that never touched
// them plays exactly as before.
#pragma once

#include <cstdint>
#include <string>

namespace sonora::model {

inline constexpr float kHpfMinHz = 20.0f;
inline constexpr float kHpfMaxHz = 2000.0f;
inline constexpr float kHpfDefaultHz = 80.0f;
inline constexpr float kLpfMinHz = 1000.0f;
inline constexpr float kLpfMaxHz = 20000.0f;
inline constexpr float kLpfDefaultHz = 12000.0f;
// The two slopes offered, in dB per octave.
inline constexpr std::uint8_t kFilterSlopeGentle = 12;
inline constexpr std::uint8_t kFilterSlopeSteep = 24;

struct TrackFilter {
    bool enabled = false;
    float freq_hz = kHpfDefaultHz;
    std::uint8_t slope_db = kFilterSlopeGentle;
    bool operator==(const TrackFilter& o) const {
        return enabled == o.enabled && freq_hz == o.freq_hz && slope_db == o.slope_db;
    }
    bool operator!=(const TrackFilter& o) const { return !(*this == o); }
};

struct TrackFilters {
    TrackFilter hp{false, kHpfDefaultHz, kFilterSlopeGentle};
    TrackFilter lp{false, kLpfDefaultHz, kFilterSlopeGentle};
    bool is_default() const { return *this == TrackFilters{}; }
    bool operator==(const TrackFilters& o) const { return hp == o.hp && lp == o.lp; }
    bool operator!=(const TrackFilters& o) const { return !(*this == o); }
};

// Each frequency into its range, an unknown slope to 12, a non-finite
// frequency to the default: what an interface sends after a drag.
TrackFilters clamp_track_filters(TrackFilters f);
// Empty when every value is in range, otherwise why, with `where` the
// field ("hp.freq_hz"). The model and the file refuse rather than clamp.
std::string track_filters_problem(const TrackFilters& f, std::string& where);

}  // namespace sonora::model
