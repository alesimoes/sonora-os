// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdio>
#include <string>

#include "sonora/ui_mix_balance/mix_balance_model.h"

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

#define CHECK_EQ_STR(a, b)                                                                   \
    do {                                                                                     \
        const std::string a_ = (a), b_ = (b);                                                \
        if (a_ != b_) {                                                                      \
            std::fprintf(stderr, "FAIL %s:%d\n  got:  %s\n  want: %s\n", __FILE__, __LINE__, \
                         a_.c_str(), b_.c_str());                                            \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace sonora::ui_mix_balance::test {

namespace analyze = sonora::analyze;

inline Config config(bool render = true) {
    Config c;
    c.tracks = {{"1", "Lead Vox"}, {"2", "Bass"}, {"3", "Pad"}};
    c.session_length_s = 222.0;
    c.render_available = render;
    c.loudest_start_s = 40.0;
    // Every strip has room, unless a test says otherwise.
    c.strips = [](const std::string& key, StripSlots& s) {
        s.op_id = key == "bus" ? 0 : static_cast<model::Id>(std::stoul(key));
        s.name = key == "bus" ? "Master" : "Track " + key;
        s.free = {0, 1, 2, 3};
        return true;
    };
    // A table whose tilt-free levels are all zero: the target is flat.
    c.target_table = [](const std::string&, analyze::MixBandArray& a) {
        a.fill(0.0);
        return true;
    };
    return c;
}

inline analyze::ProposalStep eq_step(std::initializer_list<analyze::ProposalParam> params) {
    analyze::ProposalStep s;
    s.plugin_id = "eq";
    s.params = params;
    return s;
}

inline analyze::FeatureResidual residual(const char* family, const char* value, double distance, double tol) {
    analyze::FeatureResidual r;
    r.family = family;
    r.value = value;
    r.distance = distance;
    r.tolerance = tol;
    r.verdict = analyze::verdict_for(distance, tol);
    if (r.verdict != analyze::Verdict::Green) r.note = "not cleared";
    return r;
}

// A bus 6 dB heavy in band 2 before, 1 dB after; a bus EQ cut and a track EQ.
inline analyze::MixBalanceReport report(bool with_proposal = true) {
    analyze::MixBalanceReport r;
    r.target = "rock";
    r.target_provisional = true;
    r.region_end_s = 222.0;
    r.before.bus_spectrum.valid = r.after.bus_spectrum.valid = true;
    r.before.bus_spectrum.db = {0, 0, 7, 0, 0, 0, 0, 0};
    r.after.bus_spectrum.db = {0, 0, 1, 0, 0, 0, 0, 0};
    r.before.masking = {{"2", "3", 20, 0.34, 3.0}, {"1", "3", 24, 0.21, 2.0}};
    r.after.masking = {{"2", "3", 20, 0.12, 0.4}, {"1", "3", 24, 0.21, 2.0}};
    // The parser refuses a masking cell that names a track the features do not list.
    for (const char* id : {"1", "2", "3"}) {
        analyze::TrackFeatures t;
        t.track_id = id;
        r.before.tracks.push_back(t);
        r.after.tracks.push_back(t);
    }
    r.proposal.leader = "1";
    if (with_proposal) {
        r.proposal.bus.steps.push_back(eq_step({{"bell2_on", 1}, {"bell2_freq", 220}, {"bell2_gain", -3.0}, {"bell2_q", 1.4}}));
        analyze::TrackChain t;
        t.track_id = "2";
        t.chain.steps.push_back(eq_step({{"hpf_on", 1}, {"hpf_freq", 30}, {"bell1_gain", -2.0}, {"bell1_freq", 2800}, {"bell1_q", 1.2}}));
        r.proposal.tracks.push_back(std::move(t));
        r.proposal.diff = {"Bus: EQ -3.0 dB @ 220 Hz Q 1.4 - less low-mid build-up",
                           "Bass: EQ -2.0 dB @ 2800 Hz Q 1.2 - unmasks Pad"};
    }
    r.proposal.residuals = {residual("band_balance", "bus", 1.0, 2.0), residual("masking", "3", 0.4, 0.5),
                            residual("band_dynamics", "bus", 1.0, 3.0), residual("crest", "bus", 0.5, 2.0),
                            residual("loudness", "bus", 0.1, 0.5)};
    return r;
}

inline RunOutcome outcome(const analyze::MixBalanceReport& r) {
    RunOutcome o;
    o.kind = RunOutcome::Kind::Report;
    o.report = r;
    return o;
}

inline RunOutcome failure(RunOutcome::Kind k, const char* msg = "") {
    RunOutcome o;
    o.kind = k;
    o.message = msg;
    return o;
}

inline void run_to(MixBalanceModel& m, const RunOutcome& o) {
    m.begin_run();
    m.finish(o);
}

}  // namespace sonora::ui_mix_balance::test
