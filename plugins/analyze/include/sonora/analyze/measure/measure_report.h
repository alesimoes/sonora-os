// SPDX-License-Identifier: GPL-3.0-or-later
//
// The measurement report, schema version 1 (plan finisher.role_rack, 11b):
// one JSON shape shared by the CLI (`measure`, `compare`, `role-profile`),
// the rack's Learn, the Mix Assistant's Role Analysis view and the agent
// tools. A consumer that reads a version it does not know refuses the
// report instead of guessing.
//
//   {
//     "schema": "sonora.measure_report",
//     "version": 1,
//     "kind": "measure" | "compare" | "role_profile",
//     "source": "<label the caller chose; never a path it did not pass>",
//     "sample_rate": 48000,
//     "loudness": {"integrated_lufs", "lra_lu", "true_peak_dbtp", "crest_db"},
//     "stereo":   {"correlation" (-1..1), "mid_side_db" (mid minus side)},
//     "tolerances": {"lufs", "lra_lu", "crest_db", "correlation", "band_db"},
//     "bands": [ {"center_hz", "level_db", "target_db", "gain_db",
//                 "cut_here"} ... ]
//   }
//
// Bands are 1/6 octave: centres ascend, each 2^(1/6) above the previous
// (within 1 %). `level_db` is normalised by integrated LUFS. `gain_db` is
// the correction a compare or role profile suggests (0 for a plain
// measure). A band flagged `cut_here` may only be cut: a boost there is the
// mistake the reference mix's measurements warn against, so the validator
// refuses it rather than leaving it to every consumer.
#pragma once

#include <string>
#include <vector>

#include "sonora/json/json.h"

namespace sonora::analyze::measure {

inline constexpr const char* kReportSchema = "sonora.measure_report";
inline constexpr int kReportVersion = 1;

enum class ReportKind { Measure, Compare, RoleProfile };

struct Loudness {
    double integrated_lufs = 0.0;
    double lra_lu = 0.0;
    double true_peak_dbtp = 0.0;
    double crest_db = 0.0;
};

struct Stereo {
    double correlation = 1.0;
    double mid_side_db = 0.0;
};

struct Tolerances {
    double lufs = 1.0;
    double lra_lu = 2.0;
    double crest_db = 1.5;
    double correlation = 0.1;
    double band_db = 1.5;
};

struct Band {
    double center_hz = 0.0;
    double level_db = 0.0;
    double target_db = 0.0;
    double gain_db = 0.0;
    bool cut_here = false;
};

struct MeasureReport {
    int version = kReportVersion;
    ReportKind kind = ReportKind::Measure;
    std::string source;
    int sample_rate = 48000;
    Loudness loudness;
    Stereo stereo;
    Tolerances tolerances;
    std::vector<Band> bands;
};

const char* to_string(ReportKind kind);

// Every rule above, on the parsed document; `error` names the first field
// that breaks one. Parsing calls it first, so a struct read from JSON has
// passed it.
bool validate(const json::Value& doc, std::string& error);

json::Value to_json(const MeasureReport& report);
bool from_json(const json::Value& doc, MeasureReport& out, std::string& error);

// Text in, text out, through the canonical writer.
bool write_report(const MeasureReport& report, std::string& out, std::string& error);
bool read_report(const std::string& text, MeasureReport& out, std::string& error);

}  // namespace sonora::analyze::measure
