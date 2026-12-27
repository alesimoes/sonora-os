// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a band of the EQ does besides its curve (ADR-0396), against
// quality.json: the types, the mid and side placement, the dynamic gain (how
// far, how fast, the same in any block size) and Listen.
#include <cmath>
#include <string>
#include <tuple>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/measure/measure.h"
#include "sonora/native/eq.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

constexpr double kFs = 48000.0;

// A bell on 1 kHz with no gain of its own that moves by `range`.
Config dynamic_bell(float range, float threshold, float attack, float release) {
    return {{"mode", 0.0f},          {"bell2_freq", 1000.0f},         {"bell2_range", range},
            {"bell2_threshold", threshold}, {"bell2_attack", attack}, {"bell2_release", release}};
}

// common/model/src/audition_params.cpp keeps Listen out of the session file by
// VST3 ParamID, which is these indices plus one.
static_assert(eq::band_ext(0, eq::kBandListen) == 39 && eq::band_ext(5, eq::kBandListen) == 74 &&
              eq::kHpfListen == 76 && eq::kLpfListen == 78);

Chans rendered(Suite& s, const Config& c, const Chans& in, std::uint32_t block = 128, bool offline = false) {
    auto p = s.make();
    measure::apply(*p, c);
    p->prepare(kFs, block, 2);
    measure::RenderOptions opt;
    opt.block = block;
    opt.transport.offline = offline;
    return measure::render(*p, in, {}, opt);
}

double worst_difference(const Chans& a, const Chans& b) {
    double worst = 0.0;
    for (std::size_t c = 0; c < a.size(); ++c)
        for (std::size_t i = 0; i < a[c].size(); ++i) worst = std::fmax(worst, std::fabs(double(a[c][i]) - double(b[c][i])));
    return worst;
}

// The gain in dB from sample `from` on, on one channel.
double gain_db(const Chans& in, const Chans& out, std::size_t from, std::size_t ch = 0) {
    return measure::to_db(measure::rms(out[ch], from)) - measure::to_db(measure::rms(in[ch], from));
}

void types(Suite& s) {
    struct Case {
        const char* name;
        float type;
        dsp::FilterSpec target;
    };
    const Case cases[] = {
        {"bell 1 as a low shelf", 1.0f, {dsp::Shape::LowShelf, 500.0, 0.8, 6.0}},
        {"bell 1 as a high shelf", 2.0f, {dsp::Shape::HighShelf, 500.0, 0.8, 6.0}},
        {"bell 1 as a notch", 3.0f, {dsp::Shape::Notch, 500.0, 0.8, 0.0}},
    };
    for (const Case& c : cases) {
        auto p = s.make();
        measure::apply(*p, {{"bell1_type", c.type}, {"bell1_freq", 500.0f}, {"bell1_q", 0.8f}, {"bell1_gain", 6.0f}});
        p->prepare(kFs, 128, 2);
        Chans in = measure::silence(kFs, 0.5);
        in[0][0] = in[1][0] = 1.0f;
        const Chans out = measure::render(*p, in);
        double worst = 0.0;
        for (int i = 0; i < 80; ++i) {
            const double f = 20.0 * std::pow(1000.0, i / 79.0);
            const double want = 20.0 * std::log10(std::abs(dsp::analog_response(c.target, f)));
            // The bottom of a notch is a matter of rounding, not of design.
            if (want < -20.0) continue;
            worst = std::fmax(worst, std::fabs(measure::response_db_deg(out[0], f, kFs, p->latency()).first - want));
        }
        s.check_le(std::string("type, ") + c.name + ": magnitude vs analog", worst, s.bar("eq.magnitude_db"), "dB");
    }
}

// A mid signal through a side band, and a side signal through a mid band,
// come out as they went in; each through its own band is boosted.
void placement(Suite& s) {
    Chans mid = measure::sine(kFs, 1000.0, -12.0, 0.6);
    Chans side = mid;
    for (float& v : side[1]) v = -v;
    const auto placed = [&](float where) {
        return Config{{"mode", 0.0f}, {"bell2_gain", 6.0f}, {"bell2_place", where}};
    };
    const auto from = static_cast<std::size_t>(0.2 * kFs);
    for (const auto& [name, own, other, where] :
         {std::tuple<const char*, const Chans*, const Chans*, float>{"mid", &mid, &side, 1.0f},
          std::tuple<const char*, const Chans*, const Chans*, float>{"side", &side, &mid, 2.0f}}) {
        s.check_le(std::string("placement, ") + name + ": the other signal is untouched",
                   measure::to_db(worst_difference(*other, rendered(s, placed(where), *other)) + 1e-12),
                   s.bar("eq.placement_leak_db"), "dBFS");
        const Chans out = rendered(s, placed(where), *own);
        s.check_le(std::string("placement, ") + name + ": +6 dB on its own signal, error",
                   std::fabs(gain_db(*own, out, from) - 6.0), s.bar("eq.magnitude_db"), "dB");
        double lean = 0.0;
        for (std::size_t i = 0; i < out[0].size(); ++i)
            lean = std::fmax(lean, std::fabs(std::fabs(double(out[0][i])) - std::fabs(double(out[1][i]))));
        s.check_le(std::string("placement, ") + name + ": both channels equal in size", measure::to_db(lean + 1e-12),
                   s.bar("eq.placement_leak_db"), "dBFS");
    }
}

// How far a dynamic band moves: 1 dB a dB over the threshold, to the range.
void dynamic_depth(Suite& s) {
    const double bar = s.bar("eq.dynamic_level_db");
    struct Case {
        float range;
        double level, want;
    };
    for (const Case& c : {Case{-12.0f, -45.0, 0.0}, Case{-12.0f, -24.0, -6.0}, Case{-12.0f, -6.0, -12.0},
                          Case{9.0f, -25.0, 5.0}, Case{9.0f, -10.0, 9.0}}) {
        const Chans in = measure::sine(kFs, 1000.0, c.level, 1.5);
        const Chans out = rendered(s, dynamic_bell(c.range, -30.0f, 5.0f, 50.0f), in);
        const double got = gain_db(in, out, static_cast<std::size_t>(1.0 * kFs));
        s.check_le("dynamic, threshold -30 dB, range " + std::to_string(static_cast<int>(c.range)) + " dB, tone at " +
                       std::to_string(static_cast<int>(c.level)) + " dBFS: error of the gain",
                   std::fabs(got - c.want), bar, "dB", "gain " + std::to_string(got));
    }
    // It hears its own region: a loud tone far away does not move it.
    const Chans low = measure::sine(kFs, 60.0, -6.0, 1.5);
    Config narrow = dynamic_bell(-12.0f, -30.0f, 5.0f, 50.0f);
    narrow.push_back({"bell2_q", 4.0f});
    auto p = s.make();
    measure::apply(*p, narrow);
    p->prepare(kFs, 128, 2);
    s.check_le("dynamic: a -6 dBFS tone at 60 Hz leaves a band at 1 kHz alone",
               std::fabs(gain_db(low, measure::render(*p, low), static_cast<std::size_t>(kFs))), bar, "dB");
}

// Time for the gain to cover 63 % of its way after the level steps at `at`.
double time_63(const Chans& in, const Chans& out, std::size_t at, double start_db, double end_db) {
    // One period of 1 kHz a window: the RMS of a whole period has no ripple.
    constexpr std::size_t kPeriod = 48;
    const double mark = start_db + (end_db - start_db) * (1.0 - std::exp(-1.0));
    // The band rings for a few ms after a step down, louder than the quiet
    // tone it is measured against.
    for (std::size_t i = at + static_cast<std::size_t>(0.005 * kFs); i + kPeriod < out[0].size(); ++i) {
        const double g = measure::to_db(measure::rms(out[0], i, i + kPeriod)) -
                         measure::to_db(measure::rms(in[0], i, i + kPeriod));
        if (end_db < start_db ? g <= mark : g >= mark) return (static_cast<double>(i - at) + kPeriod / 2.0) / kFs * 1e3;
    }
    return 1e9;
}

void dynamic_times(Suite& s) {
    const double bar = s.bar("eq.dynamic_time_pct");
    constexpr float kAttackMs = 40.0f, kReleaseMs = 200.0f;
    Chans in = measure::sine(kFs, 1000.0, -6.0, 2.4);
    const auto up = static_cast<std::size_t>(0.4 * kFs), down = static_cast<std::size_t>(1.2 * kFs);
    for (auto& ch : in)
        for (std::size_t i = 0; i < ch.size(); ++i)
            if (i < up || i >= down) ch[i] *= 0.01f;  // -46 dBFS, under the threshold
    const Chans out = rendered(s, dynamic_bell(-12.0f, -30.0f, kAttackMs, kReleaseMs), in);
    const double attack = time_63(in, out, up, 0.0, -12.0), release = time_63(in, out, down, -12.0, 0.0);
    s.check_le("dynamic attack, 40 ms: error of the 63 % time", std::fabs(attack / kAttackMs - 1.0) * 100.0, bar, "%",
               std::to_string(attack) + " ms");
    s.check_le("dynamic release, 200 ms: error of the 63 % time", std::fabs(release / kReleaseMs - 1.0) * 100.0, bar,
               "%", std::to_string(release) + " ms");
}

void dynamic_block_size(Suite& s) {
    const Chans in = measure::golden_input(kFs, 1.0);
    const Config c = dynamic_bell(-18.0f, -40.0f, 2.0f, 40.0f);
    const Chans whole = rendered(s, c, in, 128);
    for (std::uint32_t block : {1u, 37u, 512u})
        s.check_le("dynamic: blocks of " + std::to_string(block) + " against blocks of 128",
                   worst_difference(whole, rendered(s, c, in, block)), s.bar("golden_abs"), "abs");
}

// Listen plays the band's region of the input and nothing else.
void listen(Suite& s) {
    const auto from = static_cast<std::size_t>(0.5 * kFs);
    const auto gain_at = [&](const Config& c, double hz) {
        const Chans in = measure::sine(kFs, hz, -12.0, 1.0);
        return gain_db(in, rendered(s, c, in), from);
    };
    // The band's own gain is not in it: the input is what is being searched.
    const Config bell = {{"mode", 0.0f}, {"bell2_q", 4.0f}, {"bell2_gain", 12.0f}, {"bell2_listen", 1.0f}};
    s.check_le("listen, bell at 1 kHz: its centre at unity, error", std::fabs(gain_at(bell, 1000.0)),
               s.bar("eq.magnitude_db"), "dB");
    s.check_le("listen, bell at 1 kHz: 100 Hz", gain_at(bell, 100.0), -30.0, "dB");
    s.check_le("listen, bell at 1 kHz: 10 kHz", gain_at(bell, 10000.0), -30.0, "dB");
    const Config hpf = {{"mode", 0.0f}, {"hpf_on", 1.0f}, {"hpf_freq", 100.0f}, {"hpf_listen", 1.0f}};
    s.check_le("listen, high-pass at 100 Hz: 20 Hz, what it takes out, error", std::fabs(gain_at(hpf, 20.0)),
               s.bar("eq.magnitude_db"), "dB");
    s.check_le("listen, high-pass at 100 Hz: 2 kHz", gain_at(hpf, 2000.0), -40.0, "dB");
}

// A Listen left on is not in a bounce: sample for sample what the same EQ
// plays with it off, a dynamic band included, whose region runs either way.
void listen_not_printed(Suite& s) {
    const Chans in = measure::sine(kFs, 900.0, -12.0, 0.5);
    const Config off = {{"mode", 0.0f},        {"hpf_on", 1.0f},          {"bell1_gain", 6.0f}, {"bell2_freq", 1000.0f},
                        {"bell2_range", -9.0f}, {"bell2_threshold", -30.0f}};
    Config on = off;
    for (const char* id : {"hpf_listen", "lpf_listen", "low_shelf_listen", "high_shelf_listen", "bell1_listen",
                           "bell2_listen", "bell3_listen", "bell4_listen"}) {
        on.push_back({id, 1.0f});
    }
    s.check_le("listen, offline: difference from Listen off",
               worst_difference(rendered(s, on, in, 128, true), rendered(s, off, in, 128, true)), 0.0, "");
    const double live = worst_difference(rendered(s, on, in), rendered(s, off, in));
    s.check("listen, live: difference from Listen off", live, 0.01, live >= 0.01, "");
}

}  // namespace

void eq_bands(Suite& s) {
    types(s);
    placement(s);
    dynamic_depth(s);
    dynamic_times(s);
    dynamic_block_size(s);
    listen(s);
    listen_not_printed(s);

    // Everything new at once: the common checks run on the golden, static curve.
    const Config moving = {{"mode", 1.0f},         {"bell1_freq", 100.0f},
                           {"bell1_range", -12.0f}, {"bell1_threshold", -30.0f}, {"bell1_place", 1.0f},
                           {"bell3_range", 9.0f},   {"bell3_place", 2.0f},       {"high_shelf_range", -6.0f},
                           {"bell4_type", 3.0f}};
    measure::check_latency(s, {{"dynamic and placed, 2x", {{"mode", 1.0f}, {"bell2_range", 6.0f}, {"bell3_place", 1.0f},
                                                           {"bell3_gain", 3.0f}}},
                               {"dynamic and placed, 1x", {{"mode", 0.0f}, {"bell2_range", 6.0f}, {"bell3_place", 1.0f},
                                                           {"bell3_gain", 3.0f}}}});
    measure::check_nonfinite(s, moving);
    measure::check_reset(s, moving);
    measure::check_zipper_at(s, moving, ", dynamic bell", -6.0,
                             {"bell1_range", "bell1_threshold", "bell1_attack", "bell1_release"});
    measure::check_cpu(s, moving, ", three dynamic bands");
    const Config all = {{"mode", 0.0f},          {"low_shelf_range", -6.0f}, {"high_shelf_range", -6.0f},
                        {"bell1_range", -6.0f}, {"bell2_range", -6.0f},     {"bell3_range", -6.0f},
                        {"bell4_range", -6.0f}};
    measure::check_cpu(s, all, ", six dynamic bands, zero latency (1x)", false);
}

}  // namespace sonora::native::suites
