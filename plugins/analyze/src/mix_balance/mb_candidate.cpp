// SPDX-License-Identifier: GPL-3.0-or-later
#include "mb_candidate.h"

#include <cstdio>

namespace sonora::analyze::mixbalance {
namespace {

std::string fmt(const char* f, double a, double b = 0.0, double c = 0.0) {
    char buf[160];
    std::snprintf(buf, sizeof buf, f, a, b, c);
    return buf;
}

std::string unmask_text(const std::vector<std::string>& ids) {
    if (ids.empty()) return "";
    std::string s = " - unmasks ";
    for (std::size_t i = 0; i < ids.size(); ++i) s += (i ? ", " : "") + ids[i];
    return s;
}

void eq_lines(const std::string& who, const EqSettings& e, const std::string& tail, std::vector<std::string>& out) {
    if (e.hpf) out.push_back(who + ": high-pass " + fmt("%.0f Hz", e.hpf_freq));
    if (e.low_shelf) out.push_back(who + ": " + fmt("low shelf %+.1f dB @ %.0f Hz", e.low_gain_db, e.low_freq) + tail);
    for (int i = 0; i < e.n_bells; ++i) {
        const Bell& b = e.bells[std::size_t(i)];
        out.push_back(who + ": " + fmt("EQ %+.1f dB @ %.0f Hz Q %.2f", b.gain_db, b.freq, b.q) + tail);
    }
    if (e.high_shelf) out.push_back(who + ": " + fmt("high shelf %+.1f dB @ %.0f Hz", e.high_gain_db, e.high_freq) + tail);
    if (e.output_db != 0.0) out.push_back(who + ": " + fmt("output %+.1f dB, holds the loudness", e.output_db));
}

}  // namespace

MixBalanceProposal build_proposal(const Candidate& c, const std::vector<MixTrackInput>& inputs, const std::string& leader) {
    MixBalanceProposal p;
    p.leader = leader;
    for (std::size_t i = 0; i < inputs.size() && i < c.tracks.size(); ++i) {
        if (!c.tracks[i].eq.any()) continue;
        TrackChain t;
        t.track_id = inputs[i].track_id;
        t.chain.steps.push_back(eq_step(c.tracks[i].eq));
        p.tracks.push_back(std::move(t));
    }
    if (c.bus_eq.any()) p.bus.steps.push_back(eq_step(c.bus_eq));
    if (c.bus_mb.any()) p.bus.steps.push_back(multiband_step(c.bus_mb));
    return p;
}

std::vector<std::string> build_diff(const Candidate& c, const std::vector<MixTrackInput>& inputs) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < inputs.size() && i < c.tracks.size(); ++i)
        if (c.tracks[i].eq.any()) eq_lines("Track " + inputs[i].track_id, c.tracks[i].eq, unmask_text(c.tracks[i].unmasks), out);
    eq_lines("Bus", c.bus_eq, "", out);
    static const char* const kRange[4] = {"20-150 Hz", "150-1000 Hz", "1-6 kHz", "6-20 kHz"};
    for (std::size_t i = 0; i < 4; ++i) {
        const BandComp& b = c.bus_mb.band[i];
        if (b.ratio > 1.0)
            out.push_back(std::string("Bus: multiband ") + kRange[i] + fmt(" threshold %.1f dB, ratio %.1f:1", b.threshold_db, b.ratio));
    }
    return out;
}

}  // namespace sonora::analyze::mixbalance
