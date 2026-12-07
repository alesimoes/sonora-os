// SPDX-License-Identifier: GPL-3.0-or-later
//
// The profiles differ (ADR-0356 decision 9; the audit found three families
// of master profiles that differed by less than a listener can say):
//   1. the gate, on the data. For every pair of master profiles, the
//      mean-removed target shapes on the 24-band grid, over the
//      intersection of the two profiles' band limits, differ by rms
//      >= 0.5 dB and max >= 1.0 dB. 0.5 dB is half of one corpus band's
//      standard error (about 1 dB) and about 0.3 dB/octave of slope, so the
//      bar fails only when two profiles are practically one target; it is an
//      engineering threshold, not a perceptual one (research note section
//      6.1). No slope order is asserted, and the old 0.75 dB floor, which
//      had no source and no margin, is gone. The same bar holds for the
//      instrument profiles. A near-copy (0.15 dB/octave apart) must fail it,
//      so the bar can fail;
//   2. rendered, through the core, on pink noise and on a synthetic mix
//      (narrow, bass-heavy, muffled), every pair differs in at least one of
//      what the listener gets at the default settings: the applied Mid curve
//      (rms >= 0.25 dB), the effective compressor ratio (0.2) or, for the
//      Master, the output Side-over-Mid level (0.5 dB). A profile pair that
//      only differs on paper is a failure of the data, not of this test:
//      tune the data upward, never the bars down.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "check.h"
#include "fin_contour.h"
#include "fin_signals.h"
#include "sonora/finisher/profile.h"
#include "sonora/tonaltrim/bands.h"

using namespace fin_test;

namespace {

constexpr double kShapeRms = 0.5, kShapeMax = 1.0;
constexpr double kCurveRms = 0.25, kRatio = 0.2, kWidthDb = 0.5;

// Mean-removed difference of two targets over the bands both profiles keep.
void shape_distance(const fin::ProfileRt& a, const fin::ProfileRt& b, double& rms, double& max) {
    const fin::BandArray hz = sonora::tonaltrim::band_centres();
    const double lo = std::max(a.low_hz, b.low_hz), hi = std::min(a.high_hz, b.high_hz);
    std::vector<std::uint32_t> on;
    double ma = 0.0, mb = 0.0;
    for (std::uint32_t i = 0; i < fin::kBands; ++i)
        if (hz[i] >= lo && hz[i] <= hi) {
            on.push_back(i);
            ma += a.target_db[i];
            mb += b.target_db[i];
        }
    rms = max = 0.0;
    if (on.empty()) return;
    ma /= on.size();
    mb /= on.size();
    for (std::uint32_t i : on) {
        const double d = (a.target_db[i] - ma) - (b.target_db[i] - mb);
        rms += d * d;
        max = std::max(max, std::fabs(d));
    }
    rms = std::sqrt(rms / on.size());
}

int test_data(fin::Variant variant, const char* name) {
    const auto& set = fin::factory_profiles(variant);
    double worst_rms = 1e9, worst_max = 1e9;
    for (std::size_t i = 0; i < set.size(); ++i)
        for (std::size_t j = i + 1; j < set.size(); ++j) {
            double rms = 0.0, max = 0.0;
            shape_distance(set[i].rt, set[j].rt, rms, max);
            worst_rms = std::min(worst_rms, rms);
            worst_max = std::min(worst_max, max);
            if (rms < kShapeRms || max < kShapeMax)
                std::fprintf(stderr, "too close: %s and %s: rms %.2f dB, max %.2f dB\n", set[i].id.c_str(),
                             set[j].id.c_str(), rms, max);
            CHECK_LE(kShapeRms, rms, "target shape distance, rms (dB)");
            CHECK_LE(kShapeMax, max, "target shape distance, max (dB)");
        }
    std::printf("%s profiles, %zu pairs: closest pair rms %.2f dB, max %.2f dB (bars %.1f / %.1f)\n", name,
                set.size() * (set.size() - 1) / 2, worst_rms, worst_max, kShapeRms, kShapeMax);
    return 0;
}

// The metric can fail, and it is blind to level, as the Decider is.
int test_metric_controls() {
    const fin::ProfileRt& base = fin::factory_profiles(fin::Variant::Master)[0].rt;
    double rms = 1.0, max = 1.0;
    shape_distance(base, base, rms, max);
    CHECK(rms == 0.0 && max == 0.0);
    fin::ProfileRt louder = base;
    for (double& v : louder.target_db) v += 5.0;
    shape_distance(base, louder, rms, max);
    CHECK_LE(rms, 1e-9, "a level offset is not a difference of shape");
    const fin::BandArray hz = sonora::tonaltrim::band_centres();
    fin::ProfileRt tilted = base;
    for (std::uint32_t i = 0; i < fin::kBands; ++i) tilted.target_db[i] += 0.15 * std::log2(hz[i] / 1000.0);
    shape_distance(base, tilted, rms, max);
    std::printf("control: a copy 0.15 dB/oct away is %.2f dB rms, %.2f dB max from its original\n", rms, max);
    CHECK(rms < kShapeRms && max < kShapeMax);
    return 0;
}

// What a pair's rendered difference is made of.
struct Rendered {
    fin::BandArray applied{};  // the Mid curve at the end of the run, dB
    double ratio = 1.0;        // effective compressor ratio at the default Dynamics
    double width_db = 0.0;     // output Side over Mid, dB
    double lo = 0.0, hi = 0.0;
};

// Narrow, bass-heavy and muffled: a mix with something to correct for every
// profile, not one the pink-noise targets already sit on.
Stereo synthetic_mix(double seconds) {
    Stereo x = pink_ms(seconds, -18.0, 1.0, 7);
    shape_band(x, 90.0, 1.0, 1.0);
    shape_band(x, 3000.0, 1.5, -0.6);
    muffle(x, 7000.0);
    return x;
}

Rendered render(const fin::Profile& profile, const Stereo& x) {
    fin::FinisherCore core;
    Rendered r;
    if (!core.prepare(kFs, 2, fin::Quality::Live, profile.scope)) return r;
    fin::Params p;  // every setting at its default: what a user gets
    p.profile = profile.rt;
    core.set_params(p);
    Stereo y;
    run(core, x, y);
    r.applied = core.mid_gains();
    r.ratio = 1.0 + p.dynamics * (profile.rt.dynamics.ratio - 1.0);
    const std::size_t from = x.l.size() / 2;
    const std::vector<float> m = mid_of(y), s = side_of(y);
    r.width_db = power_db(s, from) - power_db(m, from);
    r.lo = profile.rt.low_hz;
    r.hi = profile.rt.high_hz;
    return r;
}

double curve_rms(const Rendered& a, const Rendered& b) {
    const fin::BandArray hz = sonora::tonaltrim::band_centres();
    const double lo = std::max(a.lo, b.lo), hi = std::min(a.hi, b.hi);
    double sum = 0.0;
    int n = 0;
    for (std::uint32_t i = 0; i < fin::kBands; ++i) {
        if (hz[i] < lo || hz[i] > hi) continue;
        const double d = a.applied[i] - b.applied[i];
        sum += d * d;
        ++n;
    }
    return n == 0 ? 0.0 : std::sqrt(sum / n);
}

int test_rendered(fin::Variant variant, const char* name) {
    const auto& set = fin::factory_profiles(variant);
    const double seconds = quick() ? 10.0 : 20.0;
    const Stereo sources[2] = {pink_ms(seconds, -12.0), synthetic_mix(seconds)};
    std::vector<Rendered> out[2];
    for (const fin::Profile& p : set)
        for (int k = 0; k < 2; ++k) out[k].push_back(render(p, sources[k]));
    for (std::size_t i = 0; i < set.size(); ++i)
        for (std::size_t j = i + 1; j < set.size(); ++j) {
            double curve = 0.0, width = 0.0;
            for (int k = 0; k < 2; ++k) {
                curve = std::max(curve, curve_rms(out[k][i], out[k][j]));
                width = std::max(width, std::fabs(out[k][i].width_db - out[k][j].width_db));
            }
            const double ratio = std::fabs(out[0][i].ratio - out[0][j].ratio);
            const bool wide = variant == fin::Variant::Master;
            std::printf("%-7s %-16s %-16s applied curve %.2f dB, ratio %.2f, width %.2f dB\n", name, set[i].id.c_str(),
                        set[j].id.c_str(), curve, ratio, wide ? width : 0.0);
            const bool differs = curve >= kCurveRms || ratio >= kRatio || (wide && width >= kWidthDb);
            if (!differs) std::fprintf(stderr, "no rendered difference: %s and %s\n", set[i].id.c_str(), set[j].id.c_str());
            CHECK(differs);
        }
    return 0;
}

// The densest laws (Rock 3.0, Electronic 2.6 at 100 %) on the synthetic mix,
// whose bass-heavy narrow shape is the least friendly to a glue compressor:
// the deepest gain reduction stays under the tips' `peaky` threshold at the
// default Dynamics (2.4 dB, finisher_tips.json: 60 % of the deepest a
// profile can ask) and under 3.6 dB (90 % of the 4 dB cap) at 100 %, so the
// compressor alone neither pumps nor trips the tip on steady programme.
// The true-peak margin of the same profiles is the harness suite's.
int test_compressor_reach() {
    const double seconds = quick() ? 10.0 : 20.0;
    const Stereo x = synthetic_mix(seconds);
    for (const char* id : {"rock", "electronic"}) {
        const fin::Profile* p = fin::find_profile(fin::factory_profiles(fin::Variant::Master), id);
        CHECK(p != nullptr);
        for (double amount : {0.3, 1.0}) {
            fin::FinisherCore core;
            CHECK(core.prepare(kFs, 2, fin::Quality::Live, fin::Variant::Master));
            fin::Params q;
            q.profile = p->rt;
            q.dynamics = amount;
            core.set_params(q);
            Stereo y;
            double deepest = 0.0;
            run(core, x, y, [&](std::size_t) { deepest = std::max(deepest, core.dynamics().reduction_db()); });
            std::printf("%-10s ratio %.1f, Dynamics %3.0f %%: deepest gain reduction %.2f dB\n", id, p->rt.dynamics.ratio,
                        amount * 100.0, deepest);
            CHECK_LE(deepest, amount < 0.5 ? 2.4 : 3.6, "deepest gain reduction on the synthetic mix (dB)");
        }
    }
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r = r != 0 ? r : test_data(fin::Variant::Master, "Master");
    r = r != 0 ? r : test_data(fin::Variant::Track, "Track");
    r = r != 0 ? r : test_metric_controls();
    r = r != 0 ? r : test_rendered(fin::Variant::Master, "Master");
    r = r != 0 ? r : test_rendered(fin::Variant::Track, "Track");
    r = r != 0 ? r : test_compressor_reach();
    if (r == 0) std::printf("test_native_finisher_profile_distinction: pass\n");
    return r;
}
