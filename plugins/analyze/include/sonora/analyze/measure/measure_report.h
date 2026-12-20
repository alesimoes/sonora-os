// SPDX-License-Identifier: GPL-3.0-or-later
//
// The measurement report, schema version 1 (plan finisher.role_rack, 0b and
// 11b): one JSON shape shared by the CLI (`measure`, `compare`,
// `role-profile`), the rack's Learn, the Mix Assistant's Role Analysis view
// and the agent tools. The grids are in measure_grid.h.
//
//   {
//     "schema": "sonora.measure_report", "version": 1,
//     "kind": "measure" | "compare" | "role_profile",
//     "source": "<caller's label>",
//     "role": "<catalogue role id>",          role_profile only, non-empty
//     "sample_rate": 48000,
//     "sections": [{"start_s","end_s","duration_s","frames"}, ...]   >= 1
//     "loudness": {"integrated_lufs","lra_lu","true_peak_dbtp","crest_db",
//                  "crest400_db","level_re_mix_lu" (number or null)},
//     "stereo": {"correlation","side_mid_db",
//                "bands": [{"name","correlation","side_mid_db"} x 5]},
//     "tolerances": {"lufs","lra_lu","crest_db","crest400_db","correlation","band_db",
//                    "tone_band_db","side_mid_db","level_re_mix_lu"},
//     "cut_here_rule": {"below_strongest_db","reference_db"},
//     "bands": [{"center_hz","level_db","target_db","gain_db","cut_here"} x 58],
//     "tone":  [{"name","delta_db","target_db","cut_here"} x 6]       compare, role_profile
//     "role_targets": {"level_re_mix_lu","crest400_db","lra_lu","correlation":
//                      {"raw","finished","target"}}         role_profile only
//     "paths": [{"name","stem_drop_lu","level_re_stem_db","priority",
//                "estimated"}]                              role_profile only
//   }
//
// Meanings:
//   - side_mid_db (whole and per stereo band): side power minus mid power
//     in dB, one sign everywhere: more negative = narrower.
//   - tone[].cut_here: the raw broad band is empty; a boost there
//     (delta_db or target_db > 0) is refused like a spectrum cut_here band.
//   - crest400_db: median over the louder half of the 400 ms blocks of each
//     block's peak-to-RMS, in dB (a time window, not a frequency).
//   - level_db per band: the measured signal (for role_profile, the raw
//     strip), normalised by integrated LUFS. reference_db is the strongest
//     band's level_db; a band is cut_here exactly when its level_db is more
//     than below_strongest_db under it, and a cut_here band never has
//     gain_db > 0 (a boost of an empty band is not a target).
//   - gain_db: the correction a compare or role profile suggests; 0 in a
//     plain measure.
//   - paths: a parallel path's contribution to the role (stem LUFS drop
//     when it is removed, its level re the stem); `estimated` marks values
//     derived by incoherent subtraction rather than measured.
//
// Policy: every object is closed; an unknown key is refused, as is a
// missing one. Any added, removed or renamed field, a changed grid or a
// changed meaning bumps kReportVersion, and a reader refuses a version it
// does not know instead of guessing. Numbers are written as doubles in
// their shortest round-trip form.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/measure/measure_grid.h"
#include "sonora/json/json.h"

namespace sonora::analyze::measure {

inline constexpr const char* kReportSchema = "sonora.measure_report";
inline constexpr int kReportVersion = 1;

enum class ReportKind { Measure, Compare, RoleProfile };

// A measured window in seconds of the source; end > start >= 0. There is no
// open "to the end" form: the caller states the window it measured.
struct Section {
    double start_s = 0.0;
    double end_s = 0.0;
};

struct SectionRecord {
    double start_s = 0.0;
    double end_s = 0.0;
    double duration_s = 0.0;
    long long frames = 0;
};

struct Loudness {
    double integrated_lufs = 0.0;
    double lra_lu = 0.0;
    double true_peak_dbtp = 0.0;
    double crest_db = 0.0;
    double crest400_db = 0.0;
    bool has_level_re_mix = false;
    double level_re_mix_lu = 0.0;
};

struct StereoBand {
    std::string name;   // kStereoBands order
    double correlation = 1.0;
    double side_mid_db = 0.0;
};

struct Stereo {
    double correlation = 1.0;
    double side_mid_db = 0.0;   // side minus mid power, dB (as per band)
    std::vector<StereoBand> bands;
};

// Defaults are the plan's acceptance tolerances (finisher.role_rack, 0b).
struct Tolerances {
    double lufs = 1.0;
    double lra_lu = 1.0;
    double crest_db = 1.0;
    double crest400_db = 1.0;
    double correlation = 0.05;
    double band_db = 1.5;
    double tone_band_db = 1.5;
    double side_mid_db = 1.5;
    double level_re_mix_lu = 1.0;
};

struct CutHereRule {
    double below_strongest_db = kCutHereBelowStrongestDb;
    double reference_db = 0.0;
};

struct Band {
    double center_hz = 0.0;
    double level_db = 0.0;
    double target_db = 0.0;
    double gain_db = 0.0;
    bool cut_here = false;
};

struct ToneBand {
    std::string name;   // kToneBands order
    double delta_db = 0.0;
    double target_db = 0.0;
    // The raw band holds no energy (more than below_strongest_db under the
    // raw's loudest broad band): scored only for being cut, never as a gain.
    bool cut_here = false;
};

struct ScalarTarget {
    double raw = 0.0;
    double finished = 0.0;
    double target = 0.0;
};

struct RoleTargets {
    ScalarTarget level_re_mix_lu;
    ScalarTarget crest400_db;
    ScalarTarget lra_lu;
    ScalarTarget correlation;
};

enum class PathPriority { Essential, Medium, Cosmetic, None };

struct PathContribution {
    std::string name;
    double stem_drop_lu = 0.0;
    double level_re_stem_db = 0.0;
    PathPriority priority = PathPriority::None;
    bool estimated = false;
};

struct MeasureReport {
    int version = kReportVersion;
    ReportKind kind = ReportKind::Measure;
    std::string source;
    std::string role;
    int sample_rate = 48000;
    std::vector<SectionRecord> sections;
    Loudness loudness;
    Stereo stereo;
    Tolerances tolerances;
    CutHereRule cut_here_rule;
    std::vector<Band> bands;
    std::vector<ToneBand> tone;
    RoleTargets role_targets;
    std::vector<PathContribution> paths;
};

const char* to_string(ReportKind kind);
const char* to_string(PathPriority priority);

// The record of a measured window, or false with a reason: negative start,
// end not after start, or past the source's length.
bool record_section(const Section& s, int sample_rate, double length_s,
                    SectionRecord& out, std::string& error);

// Sets reference_db to the strongest band and cut_here on every band from
// the rule, so a producer never hand-flags one.
void apply_cut_here_rule(MeasureReport& report);

// Every rule above, on the parsed document; `error` names the first field
// that breaks one. from_json runs it, so a struct read from JSON passed it.
bool validate(const json::Value& doc, std::string& error);

json::Value to_json(const MeasureReport& report);
bool from_json(const json::Value& doc, MeasureReport& out, std::string& error);

// Text in, text out, through the canonical writer. A struct that breaks
// the schema is never written.
bool write_report(const MeasureReport& report, std::string& out, std::string& error);
bool read_report(const std::string& text, MeasureReport& out, std::string& error);

}  // namespace sonora::analyze::measure
