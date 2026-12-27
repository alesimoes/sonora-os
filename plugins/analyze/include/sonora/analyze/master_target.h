// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant's target (ADR-0318 §2): a loudness target with a
// true-peak ceiling, picked from a destination table or set by hand; a
// 1/3-octave spectral target curve; and the tolerances that make a measure
// green. Offline only (sonora-analyze, the UI); allocates.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

#include "sonora/analyze/tonematch_json.h"

namespace sonora::analyze {

constexpr int kMasterTargetSchema = 1;

// Destinations, ADR-0318 §2. Sonora's default is -12 (the Bounce window opens
// at -9, but the assistant's chain owns loudness once applied); the cost panel
// says what a -14 service turns it down by.
enum class MasterDestination { Sonora, Streaming, Album, Broadcast, Custom };

inline const char* master_destination_name(MasterDestination d) noexcept {
    switch (d) {
    case MasterDestination::Sonora: return "sonora";
    case MasterDestination::Streaming: return "streaming";
    case MasterDestination::Album: return "album";
    case MasterDestination::Broadcast: return "broadcast";
    case MasterDestination::Custom: return "custom";
    }
    return "sonora";
}

inline bool parse_master_destination(std::string_view s, MasterDestination& out) noexcept {
    for (MasterDestination d : {MasterDestination::Sonora, MasterDestination::Streaming, MasterDestination::Album,
                                MasterDestination::Broadcast, MasterDestination::Custom})
        if (s == master_destination_name(d)) {
            out = d;
            return true;
        }
    return false;
}

struct LoudnessTarget {
    MasterDestination destination = MasterDestination::Sonora;
    double lufs = -12.0;
    double ceiling_dbtp = -2.0;
};

// Custom bounds (ADR-0318 §2).
constexpr double kCustomLufsMin = -30.0;
constexpr double kCustomLufsMax = -6.0;
constexpr double kCustomCeilingMin = -3.0;
constexpr double kCustomCeilingMax = -0.1;

// The preset of a destination; Custom starts from Sonora's figures.
inline LoudnessTarget destination_target(MasterDestination d) noexcept {
    switch (d) {
    case MasterDestination::Streaming: return {d, -14.0, -1.0};
    case MasterDestination::Album: return {d, -16.0, -1.0};
    case MasterDestination::Broadcast: return {d, -23.0, -1.0};
    case MasterDestination::Custom: return {d, -12.0, -2.0};
    case MasterDestination::Sonora: break;
    }
    return {MasterDestination::Sonora, -12.0, -2.0};
}

// A preset holds exactly its table row; Custom stays in its bounds.
inline bool loudness_target_valid(const LoudnessTarget& t, std::string& error) {
    if (!std::isfinite(t.lufs) || !std::isfinite(t.ceiling_dbtp)) {
        error = "master target: non-finite figure";
        return false;
    }
    if (t.destination == MasterDestination::Custom) {
        if (t.lufs < kCustomLufsMin || t.lufs > kCustomLufsMax || t.ceiling_dbtp < kCustomCeilingMin ||
            t.ceiling_dbtp > kCustomCeilingMax) {
            error = "master target: custom target out of range (-30..-6 LUFS, -3..-0.1 dBTP)";
            return false;
        }
        return true;
    }
    const LoudnessTarget p = destination_target(t.destination);
    if (t.lufs != p.lufs || t.ceiling_dbtp != p.ceiling_dbtp) {
        error = std::string("master target: '") + master_destination_name(t.destination) +
                "' is a preset; use 'custom' for other figures";
        return false;
    }
    return true;
}

// 1/3-octave bands, 40 Hz to 16 kHz (IEC 61260 nominal centres).
constexpr int kThirdOctaveBands = 27;
constexpr std::array<double, kThirdOctaveBands> kThirdOctaveHz = {
    40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800,
    1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000};

enum class CurveSource { Sonora, Reference };

// Relative level per band in dB; the shape is anchored on 500 Hz-2 kHz
// (their mean is 0), so the curve says nothing about loudness.
struct SpectralTarget {
    CurveSource source = CurveSource::Sonora;
    std::string reference_name;  // echoed verbatim, never identified (Reference only)
    std::array<double, kThirdOctaveBands> band_db{};
};

// What the chain may do to the low end (ADR-0318, amendment 2026-12-27).
// Curve: bring it to the target curve, up or down. Keep: the mix's own bass,
// where it is above the curve, is the operator's choice and is not cut (up to
// kLowKeepMaxDb over the curve; past that it is a fault). More: that, and
// kLowMoreDb of weight on top.
enum class MasterLowEnd { Curve, Keep, More };

constexpr double kLowKeepMaxDb = 4.0;
constexpr double kLowMoreDb = 2.0;

inline const char* master_low_end_name(MasterLowEnd l) noexcept {
    switch (l) {
    case MasterLowEnd::Curve: return "curve";
    case MasterLowEnd::Keep: return "keep";
    case MasterLowEnd::More: return "more";
    }
    return "curve";
}

inline bool parse_master_low_end(std::string_view s, MasterLowEnd& out) noexcept {
    for (MasterLowEnd l : {MasterLowEnd::Curve, MasterLowEnd::Keep, MasterLowEnd::More})
        if (s == master_low_end_name(l)) {
            out = l;
            return true;
        }
    return false;
}

// Green thresholds, ADR-0318 §3. Crest loss is a hard constraint of the
// search, not a weight (master_search.h).
struct MasterTolerances {
    double lufs_lu = 0.5;
    double band_core_db = 1.5;     // 125 Hz-8 kHz, each band
    double band_edge_db = 3.0;     // outside the core
    double band_rms_db = 1.0;
    double crest_loss_db = 6.0;    // 4 at -14 and below
    double quiet_gr_db = 1.0;      // gain reduction on the quiet excerpt
    double correlation_min = 0.2;
    double correlation_drop = 0.1; // not lower than input minus this
    double mono_loss_db = 3.0;     // per band, 60 Hz-8 kHz
};

// The crest limit follows the target (ADR-0318 §3): 6 dB at -12 or louder, 4 below.
inline MasterTolerances tolerances_for(const LoudnessTarget& t) noexcept {
    MasterTolerances m;
    m.crest_loss_db = t.lufs >= -12.0 ? 6.0 : 4.0;
    return m;
}

inline bool band_is_core(int band) noexcept {
    return band >= 0 && band < kThirdOctaveBands && kThirdOctaveHz[band] >= 125.0 && kThirdOctaveHz[band] <= 8000.0;
}

// ---- JSON --------------------------------------------------------------

inline json::Value loudness_target_json(const LoudnessTarget& t) {
    json::Value o = json::Value::object();
    o.set("destination", json::Value::string(master_destination_name(t.destination)));
    o.set("lufs", tonematch_json::num(t.lufs));
    o.set("ceiling_dbtp", tonematch_json::num(t.ceiling_dbtp));
    return o;
}

inline bool parse_loudness_target(const json::Value& o, LoudnessTarget& out, std::string& error) {
    namespace tj = tonematch_json;
    constexpr const char* kDoc = "master target";
    std::string dest;
    LoudnessTarget t;
    if (!tj::keys_ok(o, {"destination", "lufs", "ceiling_dbtp"}, {"destination", "lufs", "ceiling_dbtp"}, kDoc,
                     error) ||
        !tj::read_string(o, "destination", dest, kDoc, error) || !tj::read_double(o, "lufs", t.lufs, kDoc, error) ||
        !tj::read_double(o, "ceiling_dbtp", t.ceiling_dbtp, kDoc, error))
        return false;
    if (!parse_master_destination(dest, t.destination)) {
        error = "master target: unknown destination '" + dest + "'";
        return false;
    }
    if (!loudness_target_valid(t, error)) return false;
    out = t;
    return true;
}

}  // namespace sonora::analyze
