// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Modern tonal stage under change (plan finisher.role_rack S2b):
//   - a role change, and the recording entries switched on, under signal:
//     the output follows a 20 ms crossfade between the two steady renders,
//     and what departs from that crossfade above 2 kHz (where a click lives;
//     the test tone is 200 Hz) stays under -60 dBFS. The same change with no
//     ramp must fail that bar, so the measure can see a click;
//   - a change asked mid-ramp lands too, after the ramp, without a step;
//   - through the processor: role and learn_taste moved while playing give
//     no click; Classic with any role and learn_taste is bit-identical to
//     Classic without; Modern with role None does not run the stage.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "check.h"
#include "classic_render.h"
#include "sonora/dsp/biquad.h"
#include "sonora/finisher/modern/seed.h"
#include "sonora/finisher/modern/taste_layer.h"
#include "sonora/finisher/modern/tonal_profile.h"
#include "sonora/native/finisher.h"

using namespace classic_test;
using namespace sonora::native::finisher_params;
namespace fin = sonora::finisher;
namespace m = sonora::finisher::modern;
namespace dsp = sonora::dsp;

namespace {

constexpr std::uint32_t kStep = 64;
constexpr double kClickBar = 1.0e-3;  // -60 dBFS
const std::size_t kSwitchAt = 48000;  // 1 s, a multiple of kStep

const m::SeedProfile& role(std::size_t i) {
    return m::seed_entries(fin::Variant::Track)[m::seed_generic_count(fin::Variant::Track) + i];
}

std::vector<double> tone(std::size_t n, double hz, double amp) {
    std::vector<double> x(n);
    for (std::size_t i = 0; i < n; ++i) x[i] = amp * std::sin(2.0 * kPi * hz * static_cast<double>(i) / kRate);
    return x;
}

// Mono render of the layer; `change(at)` may select a key before a block.
template <typename Change>
std::vector<double> run(m::TasteLayer& layer, const std::vector<double>& x, Change&& change) {
    std::vector<float> b(x.begin(), x.end());
    for (std::size_t at = 0; at < b.size(); at += kStep) {
        change(at);
        float* io[1] = {b.data() + at};
        layer.process(io, kStep);
    }
    return std::vector<double>(b.begin(), b.end());
}

// The peak above 2 kHz (4th-order Butterworth high-pass, matched design).
double hf_peak(const std::vector<double>& r, std::size_t from, std::size_t to) {
    dsp::FilterSpec s[5];
    const int n = dsp::butterworth_sections(4, true, 2000.0, s);
    std::vector<dsp::BiquadCoeffs> c;
    for (int i = 0; i < n; ++i) c.push_back(dsp::design_matched(s[i], kRate));
    std::vector<dsp::BiquadState> st(c.size());
    double peak = 0.0;
    for (std::size_t i = 0; i < r.size(); ++i) {
        double v = r[i];
        for (std::size_t k = 0; k < c.size(); ++k) v = st[k].tick(c[k], v);
        if (i >= from && i < to) peak = std::max(peak, std::abs(v));
    }
    return peak;
}

// The click measure of one change a -> b.
double click(const std::vector<m::TonalDesign>& designs, std::size_t a, std::size_t b, double ramp_ms) {
    const std::vector<double> x = tone(2 * kSwitchAt, 200.0, 0.5);
    m::TasteLayer la, lb, ls;
    la.prepare(designs, kRate, 1, ramp_ms);
    lb.prepare(designs, kRate, 1, ramp_ms);
    ls.prepare(designs, kRate, 1, ramp_ms);
    la.snap(a);
    lb.snap(b);
    ls.snap(a);
    const std::vector<double> ya = run(la, x, [](std::size_t) {}), yb = run(lb, x, [](std::size_t) {});
    const std::vector<double> y = run(ls, x, [&](std::size_t at) {
        if (at == kSwitchAt) ls.select(b);
    });
    const double ramp = std::max(1.0, std::round(ramp_ms * 0.001 * kRate));
    std::vector<double> r(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double w = i < kSwitchAt ? 0.0 : std::min(1.0, static_cast<double>(i - kSwitchAt + 1) / ramp);
        r[i] = y[i] - ((1.0 - w) * ya[i] + w * yb[i]);
    }
    return hf_peak(r, kSwitchAt - 4800, x.size());
}

std::vector<m::TonalDesign> role_designs() {
    std::vector<m::TonalDesign> d(1);
    for (std::size_t i = 0; i < 8; ++i)
        for (bool rec : {false, true}) d.push_back(m::design_tonal(role(i).tonal, rec));
    return d;
}
std::size_t key(std::size_t r, bool rec) { return 1 + 2 * r + (rec ? 1 : 0); }

int test_no_click_on_change() {
    const auto d = role_designs();
    // None -> vocal lead (its HPF appears), vocal lead -> bass, bass -> none,
    // vocal lead's recording notches on, guitar base -> snare.
    const std::pair<std::size_t, std::size_t> moves[] = {
        {0, key(0, false)}, {key(0, false), key(2, false)}, {key(2, true), 0},
        {key(0, false), key(0, true)}, {key(3, true), key(4, false)}};
    for (const auto& [a, b] : moves) {
        const double ramped = click(d, a, b, m::kTonalRampMs), abrupt = click(d, a, b, 0.0);
        std::printf("  change %2zu -> %2zu: above 2 kHz %.2e ramped, %.2e abrupt (bar %.0e)\n", a, b, ramped,
                    abrupt, kClickBar);
        CHECK_LE(ramped, kClickBar, "ramped change residual");
    }
    // The measure sees a step: the abrupt role change is over the bar.
    CHECK(click(d, key(0, false), key(2, false), 0.0) > kClickBar);
    return 0;
}

// A change asked while a ramp runs lands after it: no jump, right end state.
int test_change_mid_ramp() {
    const auto d = role_designs();
    const std::vector<double> x = tone(2 * kSwitchAt, 200.0, 0.5);
    m::TasteLayer l, ref;
    CHECK(l.prepare(d, kRate, 1) && ref.prepare(d, kRate, 1));
    l.snap(key(0, false));
    ref.snap(key(4, false));
    const std::vector<double> y = run(l, x, [&](std::size_t at) {
        if (at == kSwitchAt) l.select(key(2, false));
        if (at == kSwitchAt + 5 * kStep) l.select(key(4, false));
    });
    const std::vector<double> yr = run(ref, x, [](std::size_t) {});
    CHECK(l.key() == key(4, false));
    double tail = 0.0;
    for (std::size_t i = x.size() - 4800; i < x.size(); ++i) tail = std::max(tail, std::abs(y[i] - yr[i]));
    CHECK_LE(tail, 1.0e-4, "end state vs the steady render");
    double step = 0.0;
    for (std::size_t i = kSwitchAt; i < kSwitchAt + 4800; ++i) step = std::max(step, std::abs(y[i] - y[i - 1]));
    // A 200 Hz tone at 0.5 moves at most 0.013 per sample; the roles' gains
    // at 200 Hz stay within +6 dB.
    CHECK_LE(step, 0.03, "sample step during the double change");
    return 0;
}

struct Event {
    std::size_t at;
    std::uint32_t index;
    float value;
};

Planar play(fin::Variant v, const std::vector<std::pair<std::uint32_t, float>>& set, const Planar& x,
            const std::vector<Event>& events) {
    auto p = fin::make_processor(v);
    for (const auto& [i, val] : set) p->set_param(i, val);
    const auto channels = static_cast<std::uint32_t>(x.size());
    Planar y(channels, std::vector<float>(x[0].size(), 0.0f));
    if (!p->prepare(kRate, kBlock, channels)) return {};
    const sonora::native::Transport tr;
    for (std::size_t at = 0; at < x[0].size(); at += kBlock) {
        std::vector<sonora::native::ParamEvent> ev;
        for (const Event& e : events)
            if (e.at >= at && e.at < at + kBlock) ev.push_back({static_cast<std::uint32_t>(e.at - at), e.index, e.value});
        const float* ip[2] = {x[0].data() + at, x[channels - 1].data() + at};
        float* op[2] = {y[0].data() + at, y[channels - 1].data() + at};
        const auto frames = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, x[0].size() - at));
        p->process(sonora::native::AudioBuffers{ip, op, nullptr, channels, 0, frames}, ev.data(),
                   static_cast<std::uint32_t>(ev.size()), tr);
    }
    return y;
}

Planar tone_planar(std::size_t n) {
    const std::vector<double> t = tone(n, 200.0, 0.3);
    Planar x(2, std::vector<float>(n));
    for (std::size_t i = 0; i < n; ++i) x[0][i] = x[1][i] = static_cast<float>(t[i]);
    return x;
}

// The processor: role None -> vocal lead -> bass, recording on, under a
// 200 Hz tone. The core glides its own profile over 250 ms; the HF content
// during the changes stays within the steady output's.
int test_processor_changes_without_click() {
    const std::size_t n = 4 * kSwitchAt;
    const Planar x = tone_planar(n);
    const std::vector<std::pair<std::uint32_t, float>> set = {
        {kTrackEngine, 1.0f}, {kTrackPathsOn, 0.0f}, {kTrackLevelMatch, 0.0f}};
    const Planar y = play(fin::Variant::Track, set, x,
                          {{kSwitchAt, kTrackRole, 1.0f},
                           {2 * kSwitchAt, kTrackRole, 3.0f},
                           {3 * kSwitchAt, kTrackLearnTaste, 1.0f}});
    CHECK(!y.empty());
    const std::vector<double> l(y[0].begin(), y[0].end());
    const double steady = hf_peak(l, kSwitchAt / 2, kSwitchAt - 1);
    for (std::size_t k = 1; k <= 3; ++k) {
        const double around = hf_peak(l, k * kSwitchAt, k * kSwitchAt + 2400);
        std::printf("  processor change %zu: above 2 kHz %.2e (steady %.2e)\n", k, around, steady);
        CHECK_LE(around, steady + kClickBar, "processor change HF peak");
    }
    return 0;
}

// Classic never runs the stage: any role and learn_taste render identical.
// Modern with role None does not either: equal to Modern with learn_taste
// moved (no role, no stage).
int test_classic_and_no_role_untouched() {
    const Planar x = make_signal(Signal::Noise, 2, static_cast<std::size_t>(0.5 * kRate));
    const Planar a = play(fin::Variant::Track, {}, x, {});
    for (float r : {1.0f, 3.0f, 8.0f}) {
        const Planar b = play(fin::Variant::Track, {{kTrackRole, r}, {kTrackLearnTaste, 1.0f}}, x,
                              {{kBlock * 10, kTrackRole, 2.0f}, {kBlock * 20, kTrackLearnTaste, 0.0f}});
        CHECK(!a.empty() && a == b);
    }
    const Planar ma = play(fin::Variant::Track, {{kTrackEngine, 1.0f}}, x, {});
    const Planar mb = play(fin::Variant::Track, {{kTrackEngine, 1.0f}, {kTrackLearnTaste, 1.0f}}, x,
                           {{kBlock * 10, kTrackLearnTaste, 0.0f}});
    CHECK(!ma.empty() && ma == mb);
    // And Modern with a role does differ: the stage is on.
    const Planar mr = play(fin::Variant::Track, {{kTrackEngine, 1.0f}, {kTrackRole, 1.0f}}, x, {});
    CHECK(!mr.empty() && mr != ma);
    for (const auto& ch : mr)
        for (float v : ch) CHECK(std::isfinite(v));
    return 0;
}

int test_learn_taste_param() {
    auto p = fin::make_processor(fin::Variant::Track);
    const auto& info = p->descriptor().params[kTrackLearnTaste];
    CHECK(std::string(info.id) == "learn_taste" && info.def == 0.0f && info.absent_value == 0.0f);
    CHECK(!info.automatable && !info.reconfigures && kTrackLearnTaste + 1 == kTrackHicutHz);
    return 0;
}

}  // namespace

int main() {
    int r = test_no_click_on_change();
    r = r != 0 ? r : test_change_mid_ramp();
    r = r != 0 ? r : test_processor_changes_without_click();
    r = r != 0 ? r : test_classic_and_no_role_untouched();
    r = r != 0 ? r : test_learn_taste_param();
    if (r == 0) std::printf("test_native_finisher_modern_tonal_switch: pass\n");
    return r;
}
