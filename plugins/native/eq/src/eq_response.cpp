// SPDX-License-Identifier: GPL-3.0-or-later
//
// The EQ's analytic response (ADR-0272): the same matched second-order
// designs process() runs (Vicanek 2016, common/dsp/biquad.h), evaluated at
// the parameter targets from a copy of the values. Band numbering for
// frequency(): 0 high-pass, 1 low-pass, 2 low shelf, 3 high shelf, 4-7 the
// bells. What it does not show (ADR-0396): a dynamic band is drawn at its set
// gain, where it stands below its threshold; and a band placed on the mid or
// the side is drawn as if it were on both, so the whole curve is every band
// together. The model is a pure function of its arguments: no state, no
// allocation, any thread.
#include <cmath>
#include <complex>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/native/eq.h"
#include "sonora/native/response.h"

#include "eq_bands.h"

namespace sonora::native {

namespace {

using namespace eq;

constexpr int kBandCount = eqdsp::kBands;
constexpr float kBellFreq[4] = {250.0f, 1000.0f, 3000.0f, 8000.0f};

// The sections of one band; n == 0 means the band is off or at 0 dB, an
// identity.
struct Sections {
    dsp::BiquadCoeffs c[5];
    int n = 0;
};

Sections design_band(const ParamSnapshot& p, int band, double irate) noexcept {
    Sections s;
    const auto v = [&](std::uint32_t i, float def) { return p.get(i, def); };
    const auto filter = [&](bool hp, std::uint32_t on, std::uint32_t f, std::uint32_t slope) {
        if (v(on, 0.0f) < 0.5f) return;
        const int slope_i = dsp::clamp(static_cast<int>(std::lround(v(slope, 1.0f))), 0, 5);
        dsp::FilterSpec secs[5];
        const int count = dsp::butterworth_sections(kSlopes[slope_i] / 6, hp, v(f, hp ? 80.0f : 18000.0f), secs);
        for (int k = 0; k < count && k < 5; ++k) s.c[s.n++] = dsp::design_matched(secs[k], irate);
    };
    const auto shaped = [&](int gain_band, float fdef, float qdef) {
        const eqdsp::GainBand& id = eqdsp::kGainBandParams[gain_band];
        if (v(id.on, 1.0f) < 0.5f) return;
        const int type = static_cast<int>(
            std::lround(v(band_ext(gain_band, kBandType), static_cast<float>(id.type))));
        const double g = v(id.gain, 0.0f);
        if (g == 0.0 && type != kTypeNotch) return;
        s.c[s.n++] = dsp::design_matched(eqdsp::band_spec(type, v(id.freq, fdef), v(id.q, qdef), g), irate);
    };
    switch (band) {
        case 0: filter(true, kHpfOn, kHpfFreq, kHpfSlope); break;
        case 1: filter(false, kLpfOn, kLpfFreq, kLpfSlope); break;
        case 2: shaped(0, 100.0f, 0.7071f); break;
        case 3: shaped(1, 10000.0f, 0.7071f); break;
        default: shaped(band - eqdsp::kFirstGainBand, kBellFreq[band - 4], 1.0f);
    }
    return s;
}

class EqResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Frequency; }
    bool spectrum() const noexcept override { return true; }
    std::uint32_t bands(const ParamSnapshot&) const noexcept override { return kBandCount; }

    void frequency(const ParamSnapshot& p, double sample_rate, const float* hz, float* db, std::uint32_t n,
                   int band) const noexcept override {
        // Analog matched mode runs the bands at twice the session rate.
        const double irate = (sample_rate > 0.0 ? sample_rate : 48000.0) * (p.get(kMode, 0.0f) >= 0.5f ? 2.0 : 1.0);
        Sections secs[kBandCount];
        const bool all = band < 0;
        for (int b = 0; b < kBandCount; ++b)
            if (all || b == band) secs[b] = design_band(p, b, irate);
        const double out_db = all ? p.get(kOutput, 0.0f) : 0.0;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double f = dsp::clamp(static_cast<double>(hz[i]), 1.0, 0.499 * irate);
            double mag = 1.0;
            for (int b = 0; b < kBandCount; ++b)
                for (int k = 0; k < secs[b].n; ++k) mag *= std::abs(dsp::response(secs[b].c[k], f, irate));
            db[i] = static_cast<float>(out_db + dsp::gain_to_db(mag, -200.0));
        }
    }

    std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept override {
        std::uint32_t n = 0;
        // gain == kParamCount: the band has no gain control (a filter).
        const auto add = [&](int band, std::uint32_t on, std::uint32_t f, std::uint32_t gain_i,
                             std::uint32_t wheel, float fdef, bool on_def) {
            if (n >= max) return;
            GraphNode& nd = out[n++];
            nd = GraphNode{};
            nd.band = band;
            nd.x_param = static_cast<std::int32_t>(f);
            nd.y_param = gain_i == kParamCount ? -1 : static_cast<std::int32_t>(gain_i);
            nd.wheel_param = static_cast<std::int32_t>(wheel);
            nd.bypass_param = static_cast<std::int32_t>(on);
            nd.x = p.get(f, fdef);
            nd.y = gain_i == kParamCount ? 0.0f : p.get(gain_i, 0.0f);
            nd.active = p.get(on, on_def ? 1.0f : 0.0f) >= 0.5f;
        };
        add(0, kHpfOn, kHpfFreq, kParamCount, kHpfSlope, 80.0f, false);
        add(1, kLpfOn, kLpfFreq, kParamCount, kLpfSlope, 18000.0f, false);
        add(2, kLowShelfOn, kLowShelfFreq, kLowShelfGain, kLowShelfQ, 100.0f, true);
        add(3, kHighShelfOn, kHighShelfFreq, kHighShelfGain, kHighShelfQ, 10000.0f, true);
        for (int b = 0; b < 4; ++b) add(4 + b, bell(b, 0), bell(b, 1), bell(b, 2), bell(b, 3), kBellFreq[b], true);
        return n;
    }
};

const EqResponse kModel;

}  // namespace

const ResponseModel* eq_response() noexcept { return &kModel; }

}  // namespace sonora::native
