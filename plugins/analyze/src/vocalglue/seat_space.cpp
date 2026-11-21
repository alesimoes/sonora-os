// SPDX-License-Identifier: GPL-3.0-or-later
#include "seat_space.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace sonora::analyze::vocalglue {
namespace {

struct Dim {
    double lo, hi, seed;
    bool log;
};

// Ranges are the plan's: HPF + 2 bells + air shelf on the eq, a short plate
// (decay <= 1.2 s, pre-delay), a slap, cuts of at most 3 dB, ducking light.
const Dim kDims[kSeatDims] = {
    {-12.0, 24.0, 0.0, false},     // level
    {60.0, 160.0, 80.0, true},     // hpf
    {180.0, 500.0, 300.0, true},   // low freq
    {-5.0, 2.0, 0.0, false},       // low gain
    {1500.0, 5000.0, 3000.0, true},
    {-3.0, 6.0, 0.0, false},       // presence gain
    {-2.0, 5.0, 0.0, false},       // air
    {-40.0, 0.0, 0.0, false},      // de-esser threshold (0 = never triggers: left out)
    {-24.0, 0.0, -6.0, false},     // compressor threshold
    {1.2, 4.0, 2.0, false},        // ratio
    {0.0, 9.0, 0.0, false},        // saturator drive (below 0.5 = left out)
    {0.0, 70.0, 0.0, false},       // vocal_balance depth (below 5 = left out)
    {-32.0, -14.0, -22.0, false},  // reverb send
    {0.3, 1.2, 0.8, false},        // reverb decay
    {5.0, 45.0, 20.0, false},      // reverb pre-delay
    {-34.0, -16.0, -26.0, false},  // delay send
    {70.0, 260.0, 120.0, true},    // delay time
    {1500.0, 4500.0, 3000.0, true},
    {-3.0, 0.0, 0.0, false},
    {-3.0, 0.0, 0.0, false},
    {-3.0, 0.0, 0.0, false},
    {-40.0, 0.0, -10.0, false},    // duck threshold re the bed RMS
};

ProposalParam pv(const char* id, double v) { return {id, v}; }

double clampd(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }

// Three decimals: the proposal is read by a person and the render uses the same number.
double round3(double v) { return std::round(v * 1000.0) / 1000.0; }

}  // namespace

SeatSpace::SeatSpace(SeatSpaceOptions options) : o_(std::move(options)) {
    o_.cut_tracks = std::min<std::size_t>(o_.cut_tracks, kMaxBedCuts);
    for (int d = 0; d < kSeatDims; ++d) {
        if (d >= kDimCutGain1 && d <= kDimCutGain3 && std::size_t(d - kDimCutGain1) >= o_.cut_tracks) continue;
        if (d == kDimCutFreq && o_.cut_tracks == 0) continue;
        if (d == kDimDuckThr && !o_.ducking) continue;
        active_.push_back(d);
    }
}

double SeatSpace::lo(int dim) { return kDims[dim].lo; }
double SeatSpace::hi(int dim) { return kDims[dim].hi; }

SeatPoint SeatSpace::seed() const {
    SeatPoint s{};
    for (int d = 0; d < kSeatDims; ++d) s[std::size_t(d)] = kDims[d].seed;
    return s;
}

std::vector<double> SeatSpace::encode(const SeatPoint& pt) const {
    std::vector<double> u;
    for (int d : active_) {
        const Dim& k = kDims[d];
        const double v = clampd(pt[std::size_t(d)], k.lo, k.hi);
        u.push_back(k.log ? std::log(v / k.lo) / std::log(k.hi / k.lo) : (v - k.lo) / (k.hi - k.lo));
    }
    return u;
}

SeatPoint SeatSpace::decode(const std::vector<double>& unit, const SeatPoint& base) const {
    SeatPoint out = base;
    for (std::size_t i = 0; i < active_.size() && i < unit.size(); ++i) {
        const Dim& k = kDims[active_[i]];
        const double x = clampd(unit[i], 0.0, 1.0);
        out[std::size_t(active_[i])] = k.log ? k.lo * std::pow(k.hi / k.lo, x) : k.lo + x * (k.hi - k.lo);
    }
    return out;
}

std::vector<ProposalStep> SeatSpace::vocal_steps(const SeatPoint& v) const {
    std::vector<ProposalStep> steps;
    ProposalStep eq;
    eq.plugin_id = "eq";
    eq.params = {pv("hpf_on", 1.0),
                 pv("hpf_freq", round3(v[kDimHpf])),
                 pv("hpf_slope", 1.0),  // 12 dB/oct
                 pv("bell1_on", 1.0),
                 pv("bell1_freq", round3(v[kDimLowFreq])),
                 pv("bell1_gain", round3(v[kDimLowGain])),
                 pv("bell1_q", 1.0),
                 pv("bell2_on", 1.0),
                 pv("bell2_freq", round3(v[kDimPresFreq])),
                 pv("bell2_gain", round3(v[kDimPresGain])),
                 pv("bell2_q", 1.2),
                 pv("high_shelf_on", 1.0),
                 pv("high_shelf_freq", 10000.0),
                 pv("high_shelf_gain", round3(v[kDimAirGain])),
                 pv("high_shelf_q", 0.7071)};
    steps.push_back(eq);

    if (v[kDimDeessThr] < -1.5) {
        ProposalStep d;
        d.plugin_id = "deesser";
        d.params = {pv("mode", 0.0),
                    pv("frequency", 6500.0),
                    pv("q", 1.4),
                    pv("threshold", round3(clampd(o_.vocal_rms_db + v[kDimDeessThr], -60.0, 0.0))),
                    pv("ratio", 4.0),
                    pv("range", 12.0)};
        steps.push_back(d);
    }

    ProposalStep c;
    c.plugin_id = "compressor";
    c.params = {pv("threshold", round3(clampd(o_.vocal_rms_db + v[kDimCompThr], -60.0, 0.0))),
                pv("ratio", round3(v[kDimCompRatio])),
                pv("knee", 6.0),
                pv("attack", 15.0),
                pv("release", 120.0),
                pv("makeup", round3(v[kDimLevel])),
                pv("auto_makeup", 0.0),
                pv("detector", 1.0)};
    steps.push_back(c);

    if (v[kDimSatDrive] >= 0.5) {
        ProposalStep s;
        s.plugin_id = "saturator";
        s.params = {pv("drive", round3(v[kDimSatDrive])), pv("mix", 40.0), pv("quality", kSaturatorEcoQuality)};
        steps.push_back(s);
    }
    if (v[kDimVbDepth] >= 5.0) {
        ProposalStep b;
        b.plugin_id = "vocal_balance";
        b.params = {pv("depth", round3(v[kDimVbDepth]))};
        steps.push_back(b);
    }
    return steps;
}

ProposalStep SeatSpace::reverb_step(const SeatPoint& v) const {
    ProposalStep s;
    s.target = StepTarget::NewAux;
    s.target_id = kReverbLabel;
    s.plugin_id = "reverb";
    s.params = {pv("predelay", round3(v[kDimRevPre])),
                pv("decay", round3(v[kDimRevDecay])),
                pv("size", 60.0),
                pv("low_cut", 200.0),
                pv("high_cut", 9000.0),
                pv("width", 100.0),
                pv("mix", 100.0)};
    s.send_db = round3(v[kDimRevSend]);
    return s;
}

ProposalStep SeatSpace::delay_step(const SeatPoint& v) const {
    ProposalStep s;
    s.target = StepTarget::NewAux;
    s.target_id = kDelayLabel;
    s.plugin_id = "delay";
    s.params = {pv("sync", 0.0), pv("time_l", round3(v[kDimDlyTime])), pv("link", 1.0), pv("feedback", 20.0),
                pv("hpf", 300.0), pv("lpf", 6000.0),                    pv("mix", 100.0)};
    s.send_db = round3(v[kDimDlySend]);
    return s;
}

ProposalStep SeatSpace::duck_step(const SeatPoint& v) const {
    ProposalStep s;
    s.target = StepTarget::Bus;
    s.target_id = o_.duck_bus;
    s.plugin_id = "compressor";
    s.params = {pv("threshold", round3(clampd(o_.bed_rms_db + v[kDimDuckThr], -60.0, 0.0))),
                pv("ratio", 2.0),
                pv("knee", 6.0),
                pv("attack", 10.0),
                pv("release", 200.0),
                pv("makeup", 0.0),
                pv("auto_makeup", 0.0),
                pv("sc_hpf_on", 1.0),
                pv("sc_hpf_freq", 120.0),
                pv("external_sc", 1.0)};
    s.send_db = 0.0;  // the vocal's send to the key bus is unity
    return s;
}

ProposalStep SeatSpace::cut_step(const SeatPoint& v, std::size_t i) const {
    ProposalStep s;
    s.plugin_id = "eq";
    s.params = {pv("bell1_on", 1.0), pv("bell1_freq", round3(v[kDimCutFreq])),
                pv("bell1_gain", round3(v[std::size_t(kDimCutGain1) + i])), pv("bell1_q", 1.0)};
    return s;
}

std::vector<BedCut> SeatSpace::cuts(const SeatPoint& v, const std::vector<std::string>& ids) const {
    std::vector<BedCut> out;
    for (std::size_t i = 0; i < o_.cut_tracks && i < ids.size(); ++i) {
        const double g = round3(v[std::size_t(kDimCutGain1) + i]);
        if (g > -0.25) continue;
        BedCut c;
        c.track_id = ids[i];
        c.freq_hz = round3(v[kDimCutFreq]);
        c.gain_db = g;
        c.q = 1.0;
        out.push_back(c);
    }
    return out;
}

ChainProposal SeatSpace::chain(const SeatPoint& v) const {
    ChainProposal c;
    c.steps = vocal_steps(v);
    c.steps.push_back(reverb_step(v));
    c.steps.push_back(delay_step(v));
    if (o_.ducking) c.steps.push_back(duck_step(v));
    return c;
}

}  // namespace sonora::analyze::vocalglue
