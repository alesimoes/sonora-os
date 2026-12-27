// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock under the common harness checks (non-finite input, reset,
// denormals, zipper, golden, CPU) plus what the common sweep cannot see: its
// tone is centred, so every band is idle and nothing is in the path; the
// sweeps run again on an unbalanced, decorrelated tone with fast ballistics,
// and the reported latency is held at 0. The behaviour is
// test_stereo_lock.cpp and test_stereo_lock_bands.cpp.
#include <cmath>
#include <string>
#include <vector>

#include "sonora/measure/measure.h"
#include "sonora/native/stereo_lock.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Suite;

// R at half the level of L and in quadrature: every band corrects both
// the balance and the correlation.
Chans skewed_tone(double fs, double f, double dbfs, double seconds) {
    Chans x = measure::sine(fs, f, dbfs, seconds);
    const double w = 2.0 * 3.14159265358979323846 * f / fs;
    const double a = std::pow(10.0, dbfs / 20.0) * 0.5;
    for (std::size_t i = 0; i < x[1].size(); ++i) x[1][i] = static_cast<float>(a * std::cos(w * static_cast<double>(i)));
    return x;
}

measure::Config engaged() {
    return {{"window", 50.0f}, {"attack", 5.0f}, {"release", 50.0f}, {"threshold", 0.0f}};
}

measure::Config engaged_v2() {
    return {{"window", 50.0f},         {"threshold", 0.0f},      {"law", 1.0f},          {"b3_target", 0.9f},
            {"b3_bal_depth", 100.0f},  {"b3_depth", 100.0f},     {"b3_range", 12.0f},    {"b3_attack", 10.0f},
            {"b3_release", 50.0f},     {"b3_comp", 3.0f},        {"b3_comp_thr", -30.0f}, {"b3_comp_ratio", 4.0f}};
}

// Full-range sweeps of `ids` on a tone that every stage of band 3 works on.
void zipper_engaged(Suite& s, const measure::Config& config, const char* label, const std::vector<const char*>& ids) {
    const double fs = 48000.0;
    // 1 kHz sits in band 3 at the defaults and crosses x3 and x4 while they sweep.
    Chans in = skewed_tone(fs, 1000.0, -6.0, 3.25);
    const auto fade = static_cast<std::size_t>(0.01 * fs);
    for (auto& ch : in) {
        for (std::size_t i = 0; i < fade; ++i) ch[i] *= static_cast<float>(0.5 - 0.5 * std::cos(3.14159265358979 * i / fade));
    }
    for (const char* id : ids) {
        auto p = s.make();
        measure::apply(*p, config);
        p->prepare(fs, 128, 2);
        const std::uint32_t idx = measure::param_index(*p, id);
        const native::ParamInfo& info = p->descriptor().params[idx];
        std::vector<measure::Event> ev;
        const std::uint64_t start = static_cast<std::uint64_t>(0.25 * fs);
        for (std::uint64_t f = start; f < in[0].size(); f += 128) {
            const double t = static_cast<double>(f - start) / fs;
            const double n = t < 0.5 ? 0.5 - t : (t < 1.5 ? t - 0.5 : 1.0 - (t - 1.5));
            ev.push_back({f, idx, static_cast<float>(native::from_normalized(info, std::fmin(1.0, std::fmax(0.0, n))))});
        }
        const Chans out = measure::render(*p, in, ev);
        double worst = 0.0;
        for (const auto& ch : out) worst = std::fmax(worst, measure::hf_residue_peak(ch, fs, start));
        s.check_le(std::string("zipper, ") + label + " skewed tone: full-range sweep of '") + id + "', HF residue peak",
                   measure::to_db(worst), s.bar("zipper_dbfs"), "dBFS");
    }
}

}  // namespace

// Fast ballistics, so the half-second golden signal is corrected, not idle.
measure::Config stereo_lock_golden_config() {
    measure::Config c = engaged();
    c.push_back({"b1_balance", 1.0f});
    c.push_back({"b1_amount", 50.0f});
    return c;
}

int stereo_lock(const measure::Args& args) {
    Suite s("stereo_lock", [] { return make_stereo_lock(); }, args);
    measure::Config old_law = engaged();
    old_law.push_back({"b3_amount", 100.0f});
    old_law.push_back({"b3_target", 0.9f});
    zipper_engaged(s, old_law, "engaged", {"mix", "output", "x2", "x3", "x4", "b3_amount", "b3_target", "b3_max"});
    zipper_engaged(s, engaged_v2(), "engaged, v2",
                   {"strength", "monitor", "b3_bal_depth", "b3_depth", "b3_range", "b3_solo", "b3_comp", "b3_comp_thr",
                    "b3_comp_ratio", "b3_comp_gain"});
    for (double fs : measure::kRates) {
        auto p = s.make();
        p->prepare(fs, 128, 2);
        s.check_le("latency reported (no look-ahead, no buffering), " + std::to_string(static_cast<int>(fs)) + " Hz",
                   static_cast<double>(p->latency()), 0.0, "samples");
    }
    const measure::Config golden = stereo_lock_golden_config();
    measure::check_common(s, golden, {}, &golden);
    return s.finish();
}

}  // namespace sonora::native::suites
