// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Finisher's tips: what to fix in the mix BEFORE the Finisher has to.
// The processor corrects within its ceilings; when it is asked for more, or
// when a track is the visible cause of what the master shows, the right
// answer is a suggestion to the operator, never a larger hidden correction
// (ADR-0011 section 4.1: suggestions are shown, the operator acts).
//
// Input: snapshots, one for the master and one per track that carries a
// Finisher Track, each made from that instance's published telemetry (the
// two 24-band curves and the meters; finisher_telemetry.h). Rules: DATA
// (data/tips.json, compiled in; ADR-0172's idea), with the texts in English
// and Portuguese. Output: tips ordered by severity, each naming who, where
// and by about how much.
//
// Offline code: it allocates and builds strings, so it runs on the message
// thread or a worker, never in process(). Pure: the same snapshots and
// rules give the same tips, so it is tested without audio.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "sonora/finisher/config.h"

namespace sonora::finisher {

// One Finisher instance, as its editor sees it.
struct Snapshot {
    std::string name;     // the track's name; empty for the master
    std::string profile;  // the profile id in use ("bass", "balanced")
    bool master = true;
    BandArray excess_db{};   // measured shape minus target, per band
    BandArray applied_db{};  // what the Finisher applies, per band
    double balance_db = 0.0;  // L over R of the input
    double width_db = 0.0;    // Side over Mid of the input
    double open_db = 0.0;     // < 0 muffled, > 0 bright
    double reduction_db = 0.0;  // the compressor's gain reduction
    double sat_percent = 0.0;   // share of bands at the range ceiling
    bool stereo = true;         // false: balance and width mean nothing
};

enum class Metric { BandExcess = 0, Open, Width, Balance, Reduction, Saturation };
inline constexpr std::size_t kMetricCount = 6;
enum class Op { Above, Below, AbsAbove };
enum class Scope { Master, Track };

struct TipText {
    std::string en, pt;
};

struct TipRule {
    std::string id;
    Scope scope = Scope::Master;
    Metric metric = Metric::BandExcess;
    Op op = Op::Above;
    double lo_hz = 0.0, hi_hz = 0.0;  // BandExcess only
    double threshold = 0.0;
    double weight = 1.0;    // multiplies the severity
    double fraction = 0.75; // of the measured difference, suggested as the move
    // Master band rules: the profile ids of the tracks likely to be the
    // cause, most likely first. Track rules: the profiles the rule is for
    // (empty: any).
    std::vector<std::string> profiles;
    TipText text;         // {who} {lo} {hi} {amount} {value}
    TipText text_master;  // master rules: when no track can be named
};

struct TipRules {
    std::vector<TipRule> rules;
    std::size_t max_tips = 6;
    // Severity = weight x (1 + how far past the threshold / this). The
    // metrics have different units (dB of a band, dB of width, percent of
    // bands): this is how much of each counts as one step worse, so a tip
    // in percent does not outrank every tip in dB. Indexed by Metric.
    std::array<double, kMetricCount> severity_scale{{1.0, 1.0, 1.0, 1.0, 1.0, 1.0}};
    // A track is named as the cause of a master band problem only when its
    // own excess there has the same sign and at least this size.
    double blame_min_db = 0.5;
    double max_amount_db = 6.0;
};

struct Tip {
    std::string rule;
    std::string target;  // the track's name, or empty for the master
    double severity = 0.0;
    double value = 0.0;      // the metric that fired
    double amount_db = 0.0;  // the suggested move, rounded to 0.5 dB
    double lo_hz = 0.0, hi_hz = 0.0;
    std::string text;
};

enum class Lang { En, Pt };

bool parse_tip_rules(std::string_view text, TipRules& out, std::string& error);
// The compiled-in rules, parsed once.
const TipRules& factory_tip_rules();
std::string_view embedded_tip_rules_json();

// Mean of a per-band curve over the bands whose centre is in [lo, hi];
// 0 when none is.
double band_mean(const BandArray& curve, double lo_hz, double hi_hz);

std::vector<Tip> make_tips(const Snapshot& master, const std::vector<Snapshot>& tracks, const TipRules& rules,
                           Lang lang);
// Track-only: the tips of one instrument, when there is no master instance.
std::vector<Tip> make_track_tips(const std::vector<Snapshot>& tracks, const TipRules& rules, Lang lang);

}  // namespace sonora::finisher
