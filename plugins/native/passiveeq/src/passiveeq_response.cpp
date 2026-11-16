// SPDX-License-Identifier: GPL-3.0-or-later
//
// The passive EQ's analytic response (ADR-0272): the four matched sections
// process() runs, at the session rate, from a copy of the knob values.
// frequency() bands: 0 low boost shelf, 1 low cut shelf, 2 high boost bell,
// 3 high cut shelf. The iron stage is left out: its small-signal gain is
// unity at any drive (passiveeq.h), so the graph is the linear network.
#include <cmath>
#include <complex>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/native/passiveeq.h"
#include "sonora/native/response.h"

namespace sonora::native {

namespace {

using namespace passiveeq;

constexpr int kBandCount = 4;

int pick(const ParamSnapshot& p, std::uint32_t i, int n) noexcept {
    return dsp::clamp(static_cast<int>(std::lround(p.get(i, 0.0f))), 0, n - 1);
}

// The four sections' specs, exactly as PassiveEq::retune builds them.
void specs(const ParamSnapshot& p, double sample_rate, dsp::FilterSpec* out) noexcept {
    const double lf = kLfFreqs[pick(p, kLfFreq, 4)];
    const double hf = kHfFreqs[pick(p, kHfFreq, 7)];
    const double haf = kHfAttenFreqs[pick(p, kHfAttenFreq, 3)];
    out[0] = {dsp::Shape::LowShelf, lf, kLfBoostQ, p.get(kLfBoost, 0.0f)};
    out[1] = {dsp::Shape::LowShelf, lf * kCutRatio, kLfCutQ, -p.get(kLfAtten, 0.0f) * kCutScale};
    out[2] = {dsp::Shape::Peak, hf, p.get(kHfQ, 0.8f), p.get(kHfBoost, 0.0f)};
    out[3] = {dsp::Shape::HighShelf, haf, kHfCutQ, -p.get(kHfAtten, 0.0f)};
    for (int b = 0; b < kBandCount; ++b) out[b].freq_hz = std::fmin(out[b].freq_hz, 0.45 * sample_rate);
}

class PassiveEqResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Frequency; }
    bool spectrum() const noexcept override { return true; }
    std::uint32_t bands(const ParamSnapshot&) const noexcept override { return kBandCount; }

    void frequency(const ParamSnapshot& p, double sample_rate, const float* hz, float* db, std::uint32_t n,
                   int band) const noexcept override {
        const double fs = sample_rate > 0.0 ? sample_rate : 48000.0;
        dsp::FilterSpec sp[kBandCount];
        specs(p, fs, sp);
        dsp::BiquadCoeffs c[kBandCount];
        const bool all = band < 0;
        for (int b = 0; b < kBandCount; ++b)
            if (all || b == band) c[b] = dsp::design_matched(sp[b], fs);
        const double out_db = all ? p.get(kOutput, 0.0f) : 0.0;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double f = dsp::clamp(static_cast<double>(hz[i]), 1.0, 0.499 * fs);
            double mag = 1.0;
            for (int b = 0; b < kBandCount; ++b)
                if (all || b == band) mag *= std::abs(dsp::response(c[b], f, fs));
            db[i] = static_cast<float>(out_db + dsp::gain_to_db(mag, -200.0));
        }
    }

    std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept override {
        dsp::FilterSpec sp[kBandCount];
        specs(p, 48000.0, sp);
        // x is the design frequency; the choice parameter it drags is x_param.
        const std::int32_t x_param[kBandCount] = {kLfFreq, kLfFreq, kHfFreq, kHfAttenFreq};
        const std::int32_t y_param[kBandCount] = {kLfBoost, kLfAtten, kHfBoost, kHfAtten};
        const std::int32_t wheel[kBandCount] = {-1, -1, kHfQ, -1};
        std::uint32_t n = 0;
        for (int b = 0; b < kBandCount && n < max; ++b) {
            GraphNode& nd = out[n++];
            nd = GraphNode{};
            nd.band = b;
            nd.x_param = x_param[b];
            nd.y_param = y_param[b];
            nd.wheel_param = wheel[b];
            nd.x = static_cast<float>(sp[b].freq_hz);
            nd.y = static_cast<float>(sp[b].gain_db);
            nd.active = sp[b].gain_db != 0.0;
        }
        return n;
    }
};

const PassiveEqResponse kModel;

}  // namespace

const ResponseModel* passiveeq_response() noexcept { return &kModel; }

}  // namespace sonora::native
