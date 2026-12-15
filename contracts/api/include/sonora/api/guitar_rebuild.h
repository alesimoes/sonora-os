// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild (ADR-0379): what `sonora-analyze guitar-rebuild` measures on
// an already distorted guitar and a reference, and the chain it proposes —
// a corrective EQ on the guitar strip plus parallel aux layers (band-pass,
// optional notch, saturation, width) fed by sends.
//
// Plain data with a JSON form, schema "sonora.guitar_rebuild/1": the
// analyser writes it, the interface reads it and shows it. It is not an
// engine command. Apply reuses "mix.plan.apply" (ADR-0307): the proposal is
// turned into model operations (AddBus, AddSend, AddInsert) off the audio
// thread and sent as one MixPlanApply, so the engine applies it as one
// Compound, one undo step, refused when the session moved past the base
// revision. ADR-0379 §2 records why no new command was needed.
//
// The decoder checks shape, caps and ranges; it never clamps. A value out of
// range is the analyser's bug and is refused with a reason.
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace sonora::api {

inline constexpr const char* kGuitarRebuildSchema = "sonora.guitar_rebuild/1";

// The meter regions of the window, in this order on the wire. Fizz is a
// warning meter: its target is a ceiling, not a match.
enum class RebuildRegion : unsigned { Low, Body, LowMid, Presence, Bite, Fizz };
inline constexpr std::size_t kRebuildRegionCount = 6;
using RegionValues = std::array<double, kRebuildRegionCount>;

const char* rebuild_region_name(RebuildRegion r);   // "low", "body", ... "fizz"
// The region's edges in Hz: low 80-150, body 150-500, low_mid 500-1200,
// presence 1200-3500, bite 3500-5000, fizz 5000-9000.
double rebuild_region_low_hz(RebuildRegion r);
double rebuild_region_high_hz(RebuildRegion r);

inline constexpr std::size_t kMaxRebuildEqBands = 6;
inline constexpr std::size_t kMaxRebuildLayers = 4;
inline constexpr std::size_t kMaxRebuildNotes = 16;
inline constexpr std::size_t kMaxRebuildText = 256;
// ADR-0379 §3: the target is clamped to this per region by the analyser.
inline constexpr double kMaxRebuildTargetDb = 6.0;
inline constexpr double kMaxRebuildWidthPct = 130.0;

// What one signal measures: loudness-normalised level per region (dB,
// relative to the signal's own integrated loudness), side minus mid per
// region (dB), mud and harsh indices (dB, ADR-0379 §3) and crest factor.
struct RebuildMeasure {
    RegionValues band_db{};
    RegionValues side_db{};
    double mud_index_db = 0.0;
    double harsh_index_db = 0.0;
    double crest_db = 0.0;

    bool operator==(const RebuildMeasure& o) const {
        return band_db == o.band_db && side_db == o.side_db && mud_index_db == o.mud_index_db &&
               harsh_index_db == o.harsh_index_db && crest_db == o.crest_db;
    }
};

enum class RebuildEqKind : unsigned { Bell, LowShelf, HighShelf, HighPass, LowPass };
const char* rebuild_eq_kind_name(RebuildEqKind k);   // "bell", "low_shelf", ...

// One band of an AS EQ: 20 <= freq_hz <= 20000, |gain_db| <= 12 (ignored for
// the passes), 0.1 <= q <= 10.
struct RebuildEqBand {
    RebuildEqKind kind = RebuildEqKind::Bell;
    double freq_hz = 1000.0;
    double gain_db = 0.0;
    double q = 1.0;

    bool operator==(const RebuildEqBand& o) const {
        return kind == o.kind && freq_hz == o.freq_hz && gain_db == o.gain_db && q == o.q;
    }
};

// One parallel layer: send -> aux "<name>" -> AS EQ band-pass low_hz..high_hz
// (+ a notch when notch) -> AS Saturator at drive_db -> AS Imager at width_pct
// when width_pct != 100. 20 <= low_hz < high_hz <= 20000; notch: 20..20000 Hz,
// -12 <= notch_db <= 0, 0.1 <= notch_q <= 10; 0 <= drive_db <= 24;
// -60 <= send_db <= 6; 0 <= width_pct <= kMaxRebuildWidthPct.
struct RebuildLayer {
    std::string name;   // "Gtr Body"; 1..kMaxRebuildText, no control byte
    double low_hz = 110.0;
    double high_hz = 950.0;
    bool notch = false;
    double notch_hz = 3300.0;
    double notch_db = -3.0;
    double notch_q = 2.0;
    double drive_db = 0.0;
    double send_db = -12.0;
    double width_pct = 100.0;

    bool operator==(const RebuildLayer& o) const {
        return name == o.name && low_hz == o.low_hz && high_hz == o.high_hz && notch == o.notch &&
               notch_hz == o.notch_hz && notch_db == o.notch_db && notch_q == o.notch_q &&
               drive_db == o.drive_db && send_db == o.send_db && width_pct == o.width_pct;
    }
};

// What the offline render of the proposed chain measures, plus the two
// criteria that are not per region (ADR-0379 §3).
struct RebuildPrediction {
    RebuildMeasure measure;
    double loudness_delta_lu = 0.0;     // after - before, integrated
    double low_mono_correlation = 1.0;  // below 300 Hz, [-1, 1]

    bool operator==(const RebuildPrediction& o) const {
        return measure == o.measure && loudness_delta_lu == o.loudness_delta_lu &&
               low_mono_correlation == o.low_mono_correlation;
    }
};

struct RebuildProposal {
    RebuildMeasure current;   // the guitar as it is
    RebuildMeasure target;    // from the reference, band_db within +/-kMaxRebuildTargetDb of current
    std::vector<RebuildEqBand> corrective_eq;   // at most kMaxRebuildEqBands
    std::vector<RebuildLayer> layers;           // at most kMaxRebuildLayers, names unique
    RebuildPrediction predicted;
    // "presence cannot reach target: +2.1 dB short". Display only; at most
    // kMaxRebuildNotes, each 1..kMaxRebuildText.
    std::vector<std::string> notes;

    bool operator==(const RebuildProposal& o) const {
        return current == o.current && target == o.target && corrective_eq == o.corrective_eq &&
               layers == o.layers && predicted == o.predicted && notes == o.notes;
    }
};

// {"schema":"sonora.guitar_rebuild/1","current":{...},"target":{...},
//  "corrective_eq":[{"kind":"bell","freq_hz":..,"gain_db":..,"q":..}],
//  "layers":[{"name":..,"low_hz":..,...}],"predicted":{"measure":{...},
//  "loudness_delta_lu":..,"low_mono_correlation":..},"notes":[..]}
// A measure is {"band_db":[6],"side_db":[6],"mud_index_db":..,
// "harsh_index_db":..,"crest_db":..}. Numbers as "%.17g" in the C locale,
// so a decode gives back the same doubles.
std::string encode_rebuild_proposal(const RebuildProposal& p);
// False, with `why`, for text that is not this schema: a missing, repeated
// or unknown key, a wrong type, a non-finite number, more than a cap, or a
// value outside its range.
bool decode_rebuild_proposal(const std::string& json, RebuildProposal& out, std::string& why);
// The range checks alone, for a proposal built in memory.
bool validate_rebuild_proposal(const RebuildProposal& p, std::string& why);

}  // namespace sonora::api
