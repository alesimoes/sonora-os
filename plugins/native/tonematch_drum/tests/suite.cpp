// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum against its bars. Here: the plugin's output equals the
// NAM reference implementation's on the same networks (feather WaveNet,
// and the eco LSTM 1x16) with every control at its default; with no model
// the input passes, delayed by exactly the reported latency, and the status
// says "no model installed"; the Aligned look-ahead's latency; and the
// common checks. suite_shape.cpp holds Shape and the trim EQ against their
// designs, suite_load.cpp the load side (eco fallback, class E refusal, a
// change of model with no click).
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "sonora/dsp/resample.h"
#include "sonora/measure/measure.h"
#include "sonora/native/tonematch_drum.h"
#include "suite_load.h"
#include "test_data.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;
namespace td = tmd_test;
namespace tmd = tonematch_drum;

std::string rate_name(double fs) { return std::to_string(static_cast<int>(fs)) + " Hz"; }

double max_abs_diff(const std::vector<float>& a, const std::vector<float>& b, std::size_t lag = 0) {
    double e = 0.0;
    for (std::size_t n = lag; n < a.size() && n - lag < b.size(); ++n)
        e = std::max(e, static_cast<double>(std::fabs(a[n] - b[n - lag])));
    return e;
}

std::uint32_t resampler_latency(double fs) {
    dsp::RatePlan plan;
    std::string err;
    return dsp::plan_rates(fs, 48000.0, &plan, &err) ? plan.latency : 0;
}

// The shipped path (processor, Shape at its defaults, amp hand-over,
// kernel) against the oracle on input.f32 (plan §7 "parity", 1e-4).
void equivalence(Suite& s) {
    const std::vector<float> x = td::read_f32(td::data("input.f32"));
    const ampcab::NamModel feather = td::nam("feather.nam");
    const ampcab::NamModel eco = td::nam("lstm_1x16.nam");
    const struct {
        float variant;
        const char* ref;
        const char* what;
    } cases[] = {{2.0f, "feather.ref.f32", "feather WaveNet"}, {3.0f, "lstm_1x16.ref.f32", "eco LSTM 1x16"}};
    for (const auto& c : cases) {
        const std::vector<float> ref = td::read_f32(td::data(c.ref));
        for (std::uint32_t block : {64u, 37u}) {
            auto p = make_tonematch_drum();
            p->set_budget(tmd::Budget{1e12, 1e12});
            measure::set(*p, "timbre_variant", c.variant);
            std::string msg;
            p->load_models(feather, &eco, msg);
            p->prepare(48000.0, 128, 1);
            measure::RenderOptions opt;
            opt.block = block;
            const Chans y = measure::render(*p, Chans{x}, {}, opt);
            const bool ok = ref.size() == x.size() && y[0].size() == x.size();
            s.check_le(std::string("plugin vs the reference implementation, ") + c.what + ", block " +
                           std::to_string(block) + ": max |difference|",
                       ok ? max_abs_diff(y[0], ref) : 1.0, s.bar("tonematch_drum.equiv_abs"), "linear",
                       "8192 samples, 48 kHz");
        }
    }
}

// No model: the input, delayed by what a 48 kHz model would need, exactly;
// the status and the stage strip say why the Timbre stage is not heard.
void no_model(Suite& s) {
    for (double fs : measure::kRates) {
        auto p = make_tonematch_drum();
        p->prepare(fs, 128, 2);
        const Chans x = measure::noise(fs, -6.0, 0.25, 5u);
        const Chans y = measure::render(*p, x);
        const std::uint32_t want = resampler_latency(fs);
        s.check("no model: reported latency is a 48 kHz model's, " + rate_name(fs), p->latency(), want,
                p->latency() == want, "samples");
        std::vector<float> sum(x[0].size());
        for (std::size_t n = 0; n < sum.size(); ++n) sum[n] = (x[0][n] + x[1][n]) * 0.5f;
        double e = 0.0;
        for (std::size_t c = 0; c < 2; ++c) e = std::max(e, max_abs_diff(y[c], sum, p->latency()));
        s.check_le("no model: output is the mono input delayed by the latency, " + rate_name(fs), e, 1e-7, "linear");
        const tmd::Status st = p->status();
        const bool says = st.text == tmd::kNoModelText && st.playing == tmd::Variant::None;
        s.check("no model: status says \"no model installed\", " + rate_name(fs), says ? 1 : 0, 1, says, "", st.text);
    }
    auto p = make_tonematch_drum();
    const auto st = p->stages();
    const bool strip = st.size() == 3 && st[0].active && !st[1].active && !st[2].active &&
                       st[2].reason.find("owner decision") != std::string::npos;
    s.check("stage strip: Shape on, Timbre off without a model, Voice reserved with its reason", strip ? 1 : 0, 1,
            strip, "", st.size() == 3 ? st[1].reason + " / " + st[2].reason : "");
}

// Aligned: the contract's 1.5 ms look-ahead (latency_samples), plus the
// Timbre stage's, reported; the wet path is the input delayed by exactly
// that (no model, Shape at its defaults).
void aligned(Suite& s) {
    for (double fs : measure::kRates) {
        auto p = make_tonematch_drum();
        measure::set(*p, "aligned", 1.0f);
        p->prepare(fs, 128, 1);
        const long ahead = std::lround(::sonora::tonematch_drum::kAlignedLookaheadMs * 1e-3 * fs);
        const std::uint32_t want = static_cast<std::uint32_t>(ahead) + resampler_latency(fs);
        s.check("aligned on: latency = 1.5 ms look-ahead + Timbre's, " + rate_name(fs), p->latency(), want,
                p->latency() == want, "samples");
        const Chans x = measure::noise(fs, -6.0, 0.25, 11u, 1);
        const Chans y = measure::render(*p, x);
        const double e = max_abs_diff(y[0], x[0], p->latency());
        s.check("aligned on: output = the input delayed by the reported latency, " + rate_name(fs), e, 0.0, e == 0.0,
                "linear");
    }
}

// The factory of the common checks. A mild seeded LSTM 1x8 for the zipper
// and golden checks (a hotter network's harmonics are its effect, not a
// step; the feather network is held to the reference in equivalence()),
// and the feather network for the CPU figure, which is the product's.
bool g_cpu_feather = false;
// check_latency cross-correlates the output with the input, and a loaded
// recurrent network has a response of its own (the seeded LSTM's memory
// moves the correlation peak by hundreds of samples, at 48 kHz where the
// processor adds no delay at all): that is the model's sound, which PDC
// must not compensate (the cabinet's suite says the same, cab/tests/suite.cpp).
// So the harness's latency check runs on the plugin without a model, where
// the only delay left is the look-ahead's and the resampler's, with the
// same exact bar. A loaded plugin is tied to it by equivalence() (lag 0
// against the reference at 48 kHz) and by loaded_latency().
bool g_no_model = false;

std::unique_ptr<Processor> make_loaded() {
    auto p = make_tonematch_drum();
    if (g_no_model) return std::unique_ptr<Processor>(p.release());
    // These checks compare outputs, so the load must not be timed out by a
    // loaded or instrumented machine; class E has its own check.
    p->set_budget(tmd::Budget{1e12, 1e12});
    std::string msg;
    if (g_cpu_feather) p->load_models(td::nam("feather.nam"), nullptr, msg);
    else p->load_models(td::lstm(1, 8), nullptr, msg);
    return std::unique_ptr<Processor>(p.release());
}

// A loaded network adds no latency over the no-model plugin's: what is
// reported is the look-ahead's plus the resampler's, at every rate, in both
// modes.
void loaded_latency(Suite& s) {
    for (double fs : measure::kRates) {
        for (float aligned_on : {0.0f, 1.0f}) {
            auto bare = make_tonematch_drum();
            measure::set(*bare, "aligned", aligned_on);
            bare->prepare(fs, 128, 2);
            auto loaded = make_loaded();
            measure::set(*loaded, "aligned", aligned_on);
            loaded->prepare(fs, 128, 2);
            s.check(std::string("loaded network adds no latency over no model, ") +
                        (aligned_on > 0 ? "aligned, " : "default, ") + rate_name(fs),
                    static_cast<double>(loaded->latency()) - static_cast<double>(bare->latency()), 0.0,
                    loaded->latency() == bare->latency(), "samples", "reported " + std::to_string(loaded->latency()));
        }
    }
}

// Class E at load (ADR-0011 §3.5, ADR-0327): the feather and eco test
// networks, timed by the amp at the default budget, are accepted, and
// their figures are reported.
void class_e(Suite& s) {
    const struct {
        const char* nam;
        float variant;
        const char* what;
    } cases[] = {{"feather.nam", 2.0f, "feather"}, {"lstm_1x16.nam", 3.0f, "eco"}};
    for (const auto& c : cases) {
        auto p = make_tonematch_drum();
        measure::set(*p, "timbre_variant", c.variant);
        std::string msg;
        const ampcab::NamModel m = td::nam(c.nam);
        const auto r = c.variant == 3.0f ? p->load_models(m, &m, msg) : p->load_models(m, nullptr, msg);
        const tmd::Status st = p->status();
        s.check(std::string("class E at load, ") + c.what + ": accepted at the default budget",
                r == TonematchDrum::LoadResult::Ok ? 1 : 0, 1, r == TonematchDrum::LoadResult::Ok, "", msg);
        // The acceptance above is the bar (the amp holds the network to it,
        // scaled under sanitizers); the figures go in the report.
        s.info(std::string("class E at load, ") + c.what + ": network p99.9 per q128 block", st.p999_us, "us");
        s.info(std::string("class E at load, ") + c.what + ": network max per q128 block", st.max_us, "us");
    }
}

}  // namespace

measure::Config tonematch_drum_golden_config() {
    return {{"input_db", 3.0f},           {"transient_attack_db", 3.0f}, {"comp_threshold_db", -24.0f},
            {"comp_ratio", 3.0f},         {"eq2_gain_db", -3.0f},        {"eq4_gain_db", 2.0f},
            {"sat_drive_db", 6.0f},       {"trim_high_db", 1.5f},        {"output_db", -3.0f},
            {"mix", 0.9f}};
}

int tonematch_drum(const measure::Args& args) {
    Suite s("tonematch_drum", make_loaded, args);
    equivalence(s);
    no_model(s);
    aligned(s);
    class_e(s);
    tonematch_drum_shape::run(s);
    tonematch_drum_load::eco_fallback(s);
    tonematch_drum_load::refused(s);
    tonematch_drum_load::change_of_model(s);
    const Config golden = tonematch_drum_golden_config();
    loaded_latency(s);
    g_no_model = true;
    measure::check_latency(s, {{"default", {}}, {"aligned", {{"aligned", 1.0f}}}, {"golden", golden}});
    g_no_model = false;
    measure::check_nonfinite(s, golden);
    measure::check_reset(s, golden);
    measure::check_denormals(s, golden);
    measure::check_zipper(s, golden, "");
    measure::check_golden(s, golden);
    // Held to class E with the feather network, Shape and the trim EQ on.
    g_cpu_feather = true;
    measure::check_cpu(s, golden, "", true);
    g_cpu_feather = false;
    return s.finish();
}

}  // namespace sonora::native::suites
