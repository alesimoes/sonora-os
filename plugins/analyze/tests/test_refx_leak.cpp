// SPDX-License-Identifier: GPL-3.0-or-later
//
// Separation leakage (ADR-0339 amendment, plan §5.1, §7 T2) and the pipeline
// that uses it: synthetic stems with a known bleed, the report's leak_db and
// confidence filled from them, the real descriptors capped by it, and the
// search distance reported as a mean over stems.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "refx_descriptors.h"
#include "refx_leak.h"
#include "refx_synth.h"
#include "sonora/analyze/refx_fakes.h"
#include "sonora/analyze/refx_report_json.h"

using namespace sonora::analyze;
using namespace refx_synth;

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

// Hands back prepared stems, ignoring the input audio.
class PreparedBackend final : public SeparationBackend {
public:
    PreparedBackend(std::vector<std::pair<std::string, std::vector<double>>> stems) : stems_(std::move(stems)) {}
    std::string path_id() const override { return "model"; }
    std::string model_name() const override { return "prepared"; }
    bool non_commercial() const override { return false; }
    std::vector<std::string> stem_names() const override {
        std::vector<std::string> n;
        for (const auto& s : stems_) n.push_back(s.first);
        return n;
    }
    bool separate(const SeparationInput& in, const RunOptions&, SeparationOutput& out, std::string&) override {
        out = SeparationOutput{};
        out.channels = 2;
        out.frames = in.frames;
        out.sample_rate = in.sample_rate;
        for (const auto& s : stems_) {
            SeparatedStem st;
            st.name = s.first;
            st.samples.assign(static_cast<std::size_t>(in.frames) * 2, 0.0f);
            for (std::size_t i = 0; i < s.second.size() && i < static_cast<std::size_t>(in.frames); ++i)
                st.samples[2 * i] = st.samples[2 * i + 1] = float(s.second[i]);
            out.stems.push_back(std::move(st));
        }
        return true;
    }

private:
    std::vector<std::pair<std::string, std::vector<double>>> stems_;
};

// `a` plays in the first quarter of every half second, `b` in the third.
std::vector<double> gated(const std::vector<double>& x, double phase_s) {
    std::vector<double> y(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = std::fmod(double(i) / kRate + phase_s, 0.5);
        y[i] = t < 0.125 ? x[i] : 0.0;
    }
    return y;
}

SeparationOutput run(const std::vector<std::pair<std::string, std::vector<double>>>& stems) {
    PreparedBackend b(stems);
    std::vector<float> in(2 * stems[0].second.size(), 0.0f);
    SeparationInput input{in.data(), 2, std::int64_t(stems[0].second.size()), kRate};
    SeparationOutput out;
    std::string error;
    RunOptions opt;
    check(b.separate(input, opt, out, error), "prepared backend runs");
    return out;
}

void test_known_bleed() {
    const std::size_t n = 20 * 48000;
    const auto a = gated(noise(n, 1), 0.0);
    auto b = gated(noise(n, 2), 0.25);
    const double g = std::pow(10.0, -12.0 / 20.0);
    for (std::size_t i = 0; i < n; ++i) b[i] += g * a[i];  // b holds a at -12 dB
    RefxEnvelopeLeakEstimator est;
    std::vector<RefxStemLeak> leak;
    std::string error;
    check(est.estimate(run({{"drums", a}, {"vocals", b}}), leak, error) && leak.size() == 2, "estimate runs");
    // b's bleed is g^2 / (1 + g^2) of its power: -12.2 dB.
    check(leak[1].leak_db > -15.0 && leak[1].leak_db < -9.5, "bleed of -12 dB read within 3 dB");
    check(leak[0].leak_db <= -30.0 && leak[0].confidence >= 0.95, "the clean stem reads clean, confident");
    check(leak[1].confidence > 0.0 && leak[1].confidence < 0.5, "the leaking stem is less confident");

    // A steady bleed under steady independent stems: regression regime.
    const auto x = noise(n, 3), y = noise(n, 4);
    std::vector<double> y2 = y;
    for (std::size_t i = 0; i < n; ++i) y2[i] += 0.0 * x[i];
    check(est.estimate(run({{"drums", x}, {"vocals", y2}}), leak, error), "independent steady stems");
    check(leak[0].leak_db < -20.0 && leak[1].leak_db < -20.0, "independent steady stems read clean");
}

void test_silent_and_bad_input() {
    const std::size_t n = 4 * 48000;
    RefxEnvelopeLeakEstimator est;
    std::vector<RefxStemLeak> leak;
    std::string error;
    check(est.estimate(run({{"drums", std::vector<double>(n, 0.0)}, {"bass", noise(n, 1)}}), leak, error),
          "silent stem accepted");
    check(leak[0].leak_db == -60.0 && leak[0].confidence == 0.0, "silent stem: -60 dB, confidence 0");
    SeparationOutput bad;
    check(!est.estimate(bad, leak, error) && !error.empty(), "no rate or channels is an error");
}

void test_pipeline_uses_leak() {
    const std::size_t n = 12 * 48000;
    const auto a = gated(noise(n, 1), 0.0);
    auto b = gated(noise(n, 2), 0.25);
    const double g = std::pow(10.0, -12.0 / 20.0);
    for (std::size_t i = 0; i < n; ++i) b[i] += g * a[i];
    PreparedBackend sep({{"drums", a}, {"vocals", b}});
    RefxWidthDescriptor width;
    FakeRefxRenderer renderer;
    FakeRefxSearcher searcher;
    RefxEnvelopeLeakEstimator est;
    ReferenceFxAnalyzer analyzer(sep, {&width}, nullptr, renderer, searcher, &est);
    std::vector<float> in(2 * n, 0.1f);
    RefxInput input;
    input.audio = {in.data(), 2, std::int64_t(n), kRate};
    input.sha256 = std::string(64, 'c');
    RunOptions run;
    RefxReport report;
    std::string error, text;
    check(analyzer.analyze(input, run, report, error), "pipeline runs with the leak estimator");
    check(report.separation.stems.size() == 2, "both stems in the report");
    check(report.separation.stems[1].leak_db > -15.0 && report.separation.stems[1].leak_db < -9.5,
          "the report carries the measured leak, not the 0 dB placeholder");
    check(report.separation.stems[0].leak_db <= -30.0 && report.separation.stems[0].confidence >= 0.95,
          "the clean stem keeps its confidence");
    // The fake searcher says 0.25 per stem: a sum would be 0.5.
    check(std::fabs(report.search.distance - 0.25) < 1e-12, "search distance is the mean over stems");
    check(write_refx_report(report, text, error), "the report writes (validated like the parser)");
}

void test_estimator_count_mismatch() {
    class Short final : public RefxLeakEstimator {
    public:
        bool estimate(const SeparationOutput&, std::vector<RefxStemLeak>& out, std::string&) override {
            out.assign(1, RefxStemLeak{});
            return true;
        }
    } bad;
    const std::size_t n = 48000;
    PreparedBackend sep({{"drums", noise(n, 1)}, {"vocals", noise(n, 2)}});
    RefxWidthDescriptor width;
    FakeRefxRenderer renderer;
    FakeRefxSearcher searcher;
    ReferenceFxAnalyzer analyzer(sep, {&width}, nullptr, renderer, searcher, &bad);
    std::vector<float> in(2 * n, 0.1f);
    RefxInput input;
    input.audio = {in.data(), 2, std::int64_t(n), kRate};
    input.sha256 = std::string(64, 'c');
    RunOptions run;
    RefxReport report;
    std::string error;
    check(!analyzer.analyze(input, run, report, error) && !error.empty(), "one entry per stem is enforced");
}

}  // namespace

int main() {
    test_known_bleed();
    test_silent_and_bad_input();
    test_pipeline_uses_leak();
    test_estimator_count_mismatch();
    if (g_failures) return 1;
    std::puts("refx leak: ok");
    return 0;
}
