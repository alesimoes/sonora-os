// SPDX-License-Identifier: GPL-3.0-or-later
//
// Spectral match filter design (ADR-0379 §5): the impulse response answers with
// the curve it was made from, both phases; minimum phase is causal and front
// loaded, linear phase is symmetric with its latency removed by apply_filter;
// invalid curves are refused.
#include <cmath>
#include <cstdio>
#include <string>

#include "sonora/spectral_match/filter_design.h"

using namespace sonora::spectral_match;

namespace {

int g_fail = 0;
void check(bool ok, const std::string& what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what.c_str()), ++g_fail;
}

GainCurve test_curve() {
    GainCurve g = flat_curve(48000.0);
    for (std::size_t k = 0; k < kBins; ++k) {
        const double f = double(k) * g.bin_hz();
        double d = 0.0;
        if (f > 0.0) {
            const double x = std::log2(f / 1000.0) / (1.0 / 12.0);
            d += 6.0 * std::exp(-0.5 * x * x);                // +6 dB at 1 kHz, 1/12 octave
            d -= 9.0 / (1.0 + std::exp(-(f - 6000.0) / 300.0)); // -9 dB above 6 kHz
        }
        g.gain_db[k] = static_cast<float>(d);
    }
    return g;
}

double worst_error(const GainCurve& g, const std::vector<double>& resp, double lo, double hi) {
    double w = 0.0;
    for (std::size_t k = 0; k < kBins; ++k) {
        const double f = double(k) * g.bin_hz();
        if (f >= lo && f <= hi) w = std::max(w, std::fabs(resp[k] - g.gain_db[k]));
    }
    return w;
}

void test_response_matches_curve() {
    const GainCurve g = test_curve();
    for (Phase p : {Phase::Minimum, Phase::Linear}) {
        std::vector<float> ir;
        std::string err;
        check(design_filter(g, p, ir, err) && ir.size() == kFftSize, std::string("designed ") + phase_name(p) + ": " + err);
        const double e = worst_error(g, response_db(ir), 100.0, 10000.0);
        check(e < 0.25, std::string(phase_name(p)) + " response within 0.25 dB of the curve, 100 Hz-10 kHz (got " + std::to_string(e) + ")");
    }
}

void test_phase_shapes() {
    const GainCurve g = test_curve();
    std::vector<float> mp, lp;
    std::string err;
    check(design_filter(g, Phase::Minimum, mp, err) && design_filter(g, Phase::Linear, lp, err), "both designed");
    double total = 0.0, head = 0.0;
    for (std::size_t n = 0; n < mp.size(); ++n) {
        total += double(mp[n]) * mp[n];
        if (n < 16384) head += double(mp[n]) * mp[n];
    }
    check(head / total > 0.999, "minimum phase keeps 99.9 % of its energy in the first 16384 taps (got " + std::to_string(head / total) + ")");
    double asym = 0.0, peak = 0.0;
    for (std::size_t n = 1; n < kFftSize / 2; ++n) {
        asym = std::max(asym, std::fabs(double(lp[kFftSize / 2 + n]) - lp[kFftSize / 2 - n]));
        peak = std::max(peak, std::fabs(double(lp[kFftSize / 2 + n])));
    }
    check(asym < 1e-5 * std::max(1.0, std::fabs(double(lp[kFftSize / 2]))), "linear phase is symmetric about its centre (asymmetry " + std::to_string(asym) + ")");
    check(std::fabs(double(lp[kFftSize / 2])) > peak, "and its largest tap is the centre");
}

void test_apply_aligns_and_gains() {
    const GainCurve g = test_curve();
    const double rate = g.sample_rate;
    std::vector<float> x(static_cast<std::size_t>(rate * 3.0));
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(0.25 * std::sin(2.0 * 3.14159265358979 * 1000.0 * double(i) / rate));
    for (Phase p : {Phase::Minimum, Phase::Linear}) {
        std::vector<float> ir, y;
        std::string err;
        check(design_filter(g, p, ir, err) && apply_filter(x, ir, p, y, err) && y.size() == x.size(), std::string("applied ") + phase_name(p) + ": " + err);
        double ms = 0.0;
        for (std::size_t i = x.size() / 2; i < x.size() / 2 + 24000; ++i) ms += double(y[i]) * y[i];
        const double amp = std::sqrt(2.0 * ms / 24000.0);
        check(std::fabs(20.0 * std::log10(amp / 0.25) - 6.0) < 0.3, std::string(phase_name(p)) + ": a 1 kHz sine comes out 6 dB up (got " + std::to_string(20.0 * std::log10(amp / 0.25)) + ")");
    }
    // An impulse: linear phase gives it back where it was; minimum phase starts at it.
    std::vector<float> d(40000, 0.0f), ir, y;
    d[20000] = 1.0f;
    std::string err;
    GainCurve flat6 = flat_curve(48000.0);
    for (auto& v : flat6.gain_db) v = 6.0f;
    check(design_filter(flat6, Phase::Linear, ir, err) && apply_filter(d, ir, Phase::Linear, y, err), "impulse, linear");
    std::size_t at = 0;
    for (std::size_t i = 0; i < y.size(); ++i)
        if (std::fabs(y[i]) > std::fabs(y[at])) at = i;
    check(at == 20000, "linear phase: latency removed, the impulse stays at 20000 (got " + std::to_string(at) + ")");
    check(std::fabs(double(y[at]) - 1.9953) < 0.01, "and is 6 dB up");
    check(design_filter(flat6, Phase::Minimum, ir, err) && apply_filter(d, ir, Phase::Minimum, y, err), "impulse, minimum");
    at = 0;
    for (std::size_t i = 0; i < y.size(); ++i)
        if (std::fabs(y[i]) > std::fabs(y[at])) at = i;
    check(at == 20000, "minimum phase of a flat curve: no delay either");
}

void test_refusals() {
    GainCurve g = flat_curve(48000.0);
    std::vector<float> ir;
    std::string err;
    g.gain_db[100] = 13.0f;
    check(!design_filter(g, Phase::Minimum, ir, err) && !err.empty(), "a gain over +12 dB is refused");
    g.gain_db[100] = -25.0f;
    check(!g.valid(), "under -24 dB is not valid");
    g.gain_db[100] = std::nanf("");
    check(!g.valid(), "NaN is not valid");
    g.gain_db.resize(10);
    check(!g.valid(), "wrong size is not valid");
    GainCurve c = flat_curve(48000.0);
    c.gain_db[5] = 40.0f;
    check(clamp_curve(c) == 1 && c.gain_db[5] == float(kMaxGainDb), "clamp_curve limits and counts");
    Phase p;
    check(parse_phase("linear", p) && p == Phase::Linear && !parse_phase("zero", p), "phase names");
}

}  // namespace

int main() {
    test_response_matches_curve();
    test_phase_shapes();
    test_apply_aligns_and_gains();
    test_refusals();
    if (g_fail == 0) std::puts("dsp_spectral_match_filter: ok");
    return g_fail == 0 ? 0 : 1;
}
