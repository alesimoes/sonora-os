// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master button of AS Mastering (ADR-0389 section 10): a mix in, the
// settings of the fourteen stages out, each with the reason and the figure
// it came from. Parameters come out, never audio (ADR-0011 section 4.1). A
// stage without a reason is off; a stage the operator marked manual is left
// as he set it and only takes part in the render that finds the loudness.
//
// Offline only (sonora-analyze); allocates.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "sonora/analyze/master_search.h"
#include "sonora/mastering2/profile.h"
#include "sonora/native/mastering2.h"

namespace sonora::analyze::master2 {

namespace m2 = sonora::native::mastering2;

constexpr int kReportSchema = 1;
constexpr std::uint32_t kLowBands = m2::kCorridorBands;
constexpr std::uint32_t kWideBands = 4;  // the multiband stage's

// What the rules read. Levels are of the file as it is, before any trim.
struct Figures {
    double seconds = 0.0;
    double integrated_lufs = -200.0;
    double true_peak_dbtp = -200.0;
    double loudness_range_lu = 0.0;
    double correlation = 1.0;
    double peak_to_loudness = 0.0;
    m2::InputState input = m2::kInputOk;
    double sub_db = -120.0;       // power below 25 Hz over 40-80 Hz
    double low_side_db = -120.0;  // side over mid below 120 Hz
    // Low end: level of each sixth-octave band and its distance from the
    // straight line (dB over log frequency) through all of them.
    std::array<double, kLowBands> low_db{}, low_line_db{};
    double low_spread_db = 0.0;   // standard deviation of the distances
    double low_worst_hz = 0.0, low_worst_db = 0.0;  // the band standing out most
    double hit_db = 0.0;          // 40-100 Hz, 99th percentile over median, 20 ms
    double upper_low_db = 0.0;    // 100-250 Hz over 40-100 Hz
    double kick_hz = 0.0, tom_hz = 0.0;
    double level_p90_db = -200.0;  // 20 ms level of the louder channel
    // The multiband's four bands: the 20 ms level exceeded a tenth of the
    // time, and the spread (10th to 90th percentile) of the 3 s level.
    std::array<double, kWideBands> band_p90_db{}, band_spread_db{};
    double tone_low_db = 0.0;   // 60-250 Hz against the target curve
    double tone_mud_db = 0.0;   // 250-500 Hz
    double tone_mid_db = 0.0;   // 2-5 kHz
    double tone_air_db = 0.0;   // 8-16 kHz
    double worst_mono_loss_db = 0.0;
    double worst_mono_hz = 0.0;
    std::vector<m2::Resonance> resonances;  // narrow peaks, tallest first
    double harsh_p90_db = -200.0;  // 20 ms level around the tallest one over 2 kHz
};

bool measure(const StereoBuffer& audio, Figures& out, std::string& error);

struct Setting {
    std::string id;
    double value = 0.0;
};

struct Request {
    double target_lufs = -14.0;
    double ceiling_dbtp = -1.0;
    m2::Destination destination = m2::kDestStreaming;
    std::array<bool, m2::kStages> manual{};
    // What the console holds now, by parameter id; what is not named is at
    // its default. Only a manual stage's values, and `quality`, are used.
    std::vector<Setting> present;
};

struct StagePlan {
    bool on = false;
    bool manual = false;
    std::vector<Setting> set;          // empty for a manual stage
    std::vector<m2::Reason> reasons;   // at least one, unless manual
};

struct Plan {
    std::array<StagePlan, m2::kStages> stage;
    std::vector<Setting> console;  // of no stage: the macros and auditions, at rest
    std::vector<m2::Reason> fix_in_mix;
    m2::Profile profile;  // with every stage's reasons
};

// The rules alone: the same figures and request always give the same plan.
// The limiter's drive is the analytic guess; solve() replaces it.
Plan decide(const Figures& f, const Request& r);

struct Outcome {
    double integrated_lufs = -200.0;
    double true_peak_dbtp = -200.0;
    double loudness_range_lu = 0.0;
    double peak_to_loudness = 0.0;
    double correlation = 1.0;
    // The master through our MP3 encoder and back: an encoder adds peaks a
    // ceiling does not see. Not measured (no encoder in the build): -200.
    double mp3_true_peak_dbtp = -200.0;
};

struct Report {
    Request request;
    Figures before;
    Plan plan;
    Outcome after;
};

using Cancelled = std::function<bool()>;

// The song through a real console with the plan's settings. `out` may be
// null. False when cancelled or on an error (then `error` is not empty).
bool render(const StereoBuffer& in, const Request& r, const Plan& plan, StereoBuffer* out, Outcome& after,
            const Cancelled& cancelled, std::string& error);

// Measures, decides, and renders until the loudness is within 0.2 LU of the
// target or the limiter's range ends.
bool run(const StereoBuffer& in, const Request& r, Report& report, const Cancelled& cancelled, std::string& error);

// One line in plain words with its figures; the code itself for a reason
// this version has no words for.
std::string reason_text(const m2::Reason& reason);

std::string write_report(const Report& r, std::string& error);

// The part of a report the interface reads back.
struct ReportStage {
    bool on = false;
    bool manual = false;
    std::vector<Setting> set;
    std::vector<std::string> reasons;
};
struct ReportView {
    std::array<ReportStage, m2::kStages> stage;
    std::vector<Setting> console;
    std::vector<std::string> fix_in_mix;
    double before_lufs = -200.0, before_peak_dbtp = -200.0;
    double after_lufs = -200.0, after_peak_dbtp = -200.0;
    double mp3_peak_dbtp = -200.0;  // -200: not measured
    double target_lufs = 0.0, ceiling_dbtp = 0.0;
    std::string profile;  // read_profile()'s text
};
// On failure `out` is unchanged. A parameter id the console does not have, a
// value outside its range and an unknown schema are all refused.
bool read_report(const std::string& text, ReportView& out, std::string& error);

}  // namespace sonora::analyze::master2
