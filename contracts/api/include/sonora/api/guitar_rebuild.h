// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild (ADR-0379): what `sonora-analyze guitar-rebuild` measures on
// an already distorted guitar and a reference, and the chain it proposes —
// a corrective EQ on the guitar strip plus parallel aux layers (band-pass,
// optional notch, saturation, width) fed by sends.
//
// Plain data with a JSON form, schema "sonora.guitar_rebuild/2": the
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

#include "sonora/api/guitar_rebuild_curve.h"

namespace sonora::api {

inline constexpr const char* kGuitarRebuildSchema = "sonora.guitar_rebuild/2";

// The summary meter regions of the window (the fine curves of
// guitar_rebuild_curve.h carry the detail), in this order on the wire. Fizz is a
// warning meter: its target is a ceiling, not a match.
enum class RebuildRegion : unsigned { Low, Body, LowMid, Presence, Bite, Fizz };
inline constexpr std::size_t kRebuildRegionCount = 6;
using RegionValues = std::array<double, kRebuildRegionCount>;

const char* rebuild_region_name(RebuildRegion r);   // "low", "body", ... "fizz"
// The region's edges in Hz: low 80-150, body 150-500, low_mid 500-1200,
// presence 1200-3500, bite 3500-5000, fizz 5000-9000.
double rebuild_region_low_hz(RebuildRegion r);
double rebuild_region_high_hz(RebuildRegion r);

// The corrective EQ is a chain of AS EQ inserts on the guitar strip. One AS
// EQ holds a high-pass, a low-pass, a low shelf, a high shelf and 4 bells, so
// 8 inserts hold 32 bells; 40 bands leaves room for the passes and shelves.
inline constexpr std::size_t kMaxRebuildEqBands = 40;
inline constexpr std::size_t kMaxRebuildEqInserts = 8;
inline constexpr std::size_t kAsEqBellsPerInsert = 4;
// AS EQ's bell Q range (plugins/native/eq): Q 18 is about 1/12.5 octave
// wide, the narrowest feature the bell chain can follow (ADR-0379 §5).
inline constexpr double kMaxRebuildEqQ = 18.0;
inline constexpr std::size_t kMaxRebuildLayers = 4;
inline constexpr std::size_t kMaxRebuildNotes = 16;
inline constexpr std::size_t kMaxRebuildText = 256;
// ADR-0379 §3: the target is clamped to this per region by the analyser.
inline constexpr double kMaxRebuildTargetDb = 6.0;
inline constexpr double kMaxRebuildWidthPct = 130.0;
// The user's tolerance (owner, 2026-12-15): chosen in the window, carried
// in RebuildProposal::tolerance_db, refused outside this range.
inline constexpr double kMinRebuildToleranceDb = 0.25;
inline constexpr double kMaxRebuildToleranceDb = 6.0;
inline constexpr double kDefaultRebuildToleranceDb = 1.5;

// What one signal measures: loudness-normalised level per region (dB,
// relative to the signal's own integrated loudness), side minus mid per
// region (dB), mud and harsh indices (dB, ADR-0379 §3), crest factor, and
// the fine curve (1/96 octave or finer, never empty, ADR-0379 §5).
struct RebuildMeasure {
    RegionValues band_db{};
    RebuildCurve curve;
    RegionValues side_db{};
    double mud_index_db = 0.0;
    double harsh_index_db = 0.0;
    double crest_db = 0.0;

    bool operator==(const RebuildMeasure& o) const {
        return band_db == o.band_db && side_db == o.side_db && mud_index_db == o.mud_index_db &&
               harsh_index_db == o.harsh_index_db && crest_db == o.crest_db && curve == o.curve;
    }
};

enum class RebuildEqKind : unsigned { Bell, LowShelf, HighShelf, HighPass, LowPass };
const char* rebuild_eq_kind_name(RebuildEqKind k);   // "bell", "low_shelf", ...

// One band of an AS EQ: 20 <= freq_hz <= 20000, |gain_db| <= 12 (ignored for
// the passes), 0.1 <= q <= kMaxRebuildEqQ. Bands are packed into AS EQ inserts
// in order (rebuild_eq_insert_count).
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

// The offline spectral match's output (ADR-0379 §6): the guitar bus rendered
// through the per-bin gain curve into a new audio file, placed on a new track
// by Apply. All empty = not rendered (a preview). Paths are relative to the
// session folder, under "Audio Files/", no "..": audio_file ends ".wav",
// gains_file ends ".spectral.f32" (little-endian float32 gain in dB per FFT
// bin 0..fft_size/2), sidecar ends ".spectral.json". fft_size is a power of
// two, kMinSpectralMatchFft..kMaxSpectralMatchFft.
enum class SpectralPhase : unsigned { Minimum, Linear };
const char* spectral_phase_name(SpectralPhase p);   // "minimum", "linear"
inline constexpr unsigned kMinSpectralMatchFft = 65536;
inline constexpr unsigned kMaxSpectralMatchFft = 1048576;

struct RebuildRender {
    std::string track_name;   // "Gtr Match"; 1..kMaxRebuildText when rendered
    std::string audio_file;
    std::string gains_file;
    std::string sidecar;
    unsigned fft_size = 131072;
    SpectralPhase phase = SpectralPhase::Minimum;

    bool rendered() const { return !audio_file.empty(); }
    bool operator==(const RebuildRender& o) const {
        return track_name == o.track_name && audio_file == o.audio_file &&
               gains_file == o.gains_file && sidecar == o.sidecar && fft_size == o.fft_size &&
               phase == o.phase;
    }
};
bool validate_rebuild_render(const RebuildRender& r, std::string& why);

// Why the analyser's closed loop (ADR-0379 §5) stopped.
enum class RebuildStop : unsigned { WithinTolerance, PrecisionExhausted, BandCapReached };
const char* rebuild_stop_name(RebuildStop s);   // "within_tolerance", ...
inline constexpr unsigned kMaxRebuildIterations = 1000;

// What the last offline render of the proposed chain (through the real
// plugins) measures, the two criteria that are not per region (ADR-0379 §3),
// and how the closed loop ended: iterations run, 1..kMaxRebuildIterations.
struct RebuildPrediction {
    RebuildMeasure measure;
    double loudness_delta_lu = 0.0;     // after - before, integrated
    double low_mono_correlation = 1.0;  // below 300 Hz, [-1, 1]
    unsigned iterations = 1;
    RebuildStop stop = RebuildStop::WithinTolerance;

    bool operator==(const RebuildPrediction& o) const {
        return measure == o.measure && loudness_delta_lu == o.loudness_delta_lu &&
               low_mono_correlation == o.low_mono_correlation && iterations == o.iterations &&
               stop == o.stop;
    }
};

struct RebuildProposal {
    RebuildMeasure current;   // the guitar as it is
    RebuildMeasure target;    // from the reference, band_db within +/-kMaxRebuildTargetDb of current
    // At most kMaxRebuildEqBands, packing into at most kMaxRebuildEqInserts;
    // bells chosen greedily by largest fine deviation (ADR-0379 §5).
    std::vector<RebuildEqBand> corrective_eq;
    std::vector<RebuildLayer> layers;           // at most kMaxRebuildLayers, names unique
    // The per-bin gain the offline spectral match applied (ADR-0379 §6),
    // shown at display resolution on target.curve's grid; empty before a
    // render. The full per-bin curve is render.gains_file.
    RebuildCurve match_gain;
    RebuildRender render;
    // |target - predicted| allowed at every fine point 150 Hz-5 kHz, and the
    // most the result may sit above the target 5-9 kHz (ADR-0379 §5);
    // kMinRebuildToleranceDb..kMaxRebuildToleranceDb.
    double tolerance_db = kDefaultRebuildToleranceDb;
    RebuildPrediction predicted;
    // "presence cannot reach target: +2.1 dB short". Display only; at most
    // kMaxRebuildNotes, each 1..kMaxRebuildText.
    std::vector<std::string> notes;

    bool operator==(const RebuildProposal& o) const {
        return current == o.current && target == o.target && corrective_eq == o.corrective_eq &&
               layers == o.layers && match_gain == o.match_gain && render == o.render &&
               tolerance_db == o.tolerance_db && predicted == o.predicted &&
               notes == o.notes;
    }
};

// {"schema":"sonora.guitar_rebuild/2","current":{...},"target":{...},
//  "corrective_eq":[{"kind":"bell","freq_hz":..,"gain_db":..,"q":..}],
//  "layers":[{"name":..,"low_hz":..,...}],"match_gain":{curve},"tolerance_db":1.5,"render":{"track_name":..,
//  "audio_file":..,"gains_file":..,"sidecar":..,"fft_size":..,"phase":..},"predicted":{"measure":{...},
//  "loudness_delta_lu":..,"low_mono_correlation":..,"iterations":..,
//  "stop":"within_tolerance"},"notes":[..]}
// A measure is {"band_db":[6],"side_db":[6],"mud_index_db":..,
// "harsh_index_db":..,"crest_db":..,"curve":{"points_per_octave":96,"db":[..]}}. Numbers as "%.17g" in the C locale,
// so a decode gives back the same doubles.
std::string encode_rebuild_proposal(const RebuildProposal& p);
// False, with `why`, for text that is not this schema: a missing, repeated
// or unknown key, a wrong type, a non-finite number, more than a cap, or a
// value outside its range.
bool decode_rebuild_proposal(const std::string& json, RebuildProposal& out, std::string& why);
// The range checks alone, for a proposal built in memory. The three measure
// curves share one grid.
bool validate_rebuild_proposal(const RebuildProposal& p, std::string& why);

// How many AS EQ inserts `bands` need: 4 bells per insert, and one of each
// pass and shelf per insert.
std::size_t rebuild_eq_insert_count(const std::vector<RebuildEqBand>& bands);

// ADR-0379 §5 tolerances (owner, 2026-12-15): the result must land within.
inline constexpr double kRebuildFizzLowHz = 5000.0;
inline constexpr double kRebuildFizzHighHz = 9000.0;   // predicted <= target + tolerance here
// True when the prediction meets every tolerance; else false with the first
// miss in `why` ("fine residual +2.3 dB at 3312 Hz"). The reported verdict:
// the window shows it and warns when false, but never disables Apply (owner,
// 2026-12-15). validate_rebuild_proposal refuses stop == WithinTolerance when
// this is false.
bool rebuild_within_tolerance(const RebuildProposal& p, std::string& why);

}  // namespace sonora::api
