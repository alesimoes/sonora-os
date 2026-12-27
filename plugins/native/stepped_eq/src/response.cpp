// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stepped EQ's analytic response (ADR-0272): the matched sections
// process() runs, at the session rate, from a copy of the controls.
// frequency() bands: 0 low, 1 low mid, 2 high mid, 3 high.
#include <cmath>
#include <complex>

#include "design.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/native/response.h"

namespace sonora::native {

namespace {

using namespace stepped_eq;

constexpr float kDefaultStep = 3.0f;

int pick(const ParamSnapshot& p, std::uint32_t i, float fallback, int n) noexcept {
    return dsp::clamp(static_cast<int>(std::lround(p.get(i, fallback))), 0, n - 1);
}

dsp::FilterSpec spec_of(const ParamSnapshot& p, int b, double sample_rate) noexcept {
    const BandParams& bp = kBandParams[b];
    const int q = bp.q < 0 ? 0 : pick(p, static_cast<std::uint32_t>(bp.q), 0.0f, kQPositions);
    Band v;
    v.freq_hz = kFreqs[b][pick(p, bp.freq, kDefaultStep, kSteps)];
    v.gain_db = p.get(bp.gain, 0.0f);
    v.manual = q > 0 ? 1.0 : 0.0;
    v.manual_q = kManualQ[q];
    v.shelf = bp.shape >= 0 && p.get(static_cast<std::uint32_t>(bp.shape), 0.0f) < 0.5f;
    return band_spec(b, v, sample_rate);
}

class SteppedEqResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Frequency; }
    bool spectrum() const noexcept override { return true; }
    std::uint32_t bands(const ParamSnapshot&) const noexcept override { return kBands; }

    void frequency(const ParamSnapshot& p, double sample_rate, const float* hz, float* db, std::uint32_t n,
                   int band) const noexcept override {
        const double fs = sample_rate > 0.0 ? sample_rate : 48000.0;
        const bool all = band < 0;
        dsp::BiquadCoeffs c[kBands];
        for (int b = 0; b < kBands; ++b)
            if (all || b == band) c[b] = dsp::design_matched(spec_of(p, b, fs), fs);
        const double out_db = all ? p.get(kOutput, 0.0f) : 0.0;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double f = dsp::clamp(static_cast<double>(hz[i]), 1.0, 0.499 * fs);
            double mag = 1.0;
            for (int b = 0; b < kBands; ++b)
                if (all || b == band) mag *= std::abs(dsp::response(c[b], f, fs));
            db[i] = static_cast<float>(out_db + dsp::gain_to_db(mag, -200.0));
        }
    }

    std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept override {
        std::uint32_t n = 0;
        for (int b = 0; b < kBands && n < max; ++b) {
            const dsp::FilterSpec s = spec_of(p, b, 48000.0);
            GraphNode& nd = out[n++];
            nd = GraphNode{};
            nd.band = b;
            nd.x_param = static_cast<std::int32_t>(kBandParams[b].freq);
            nd.y_param = static_cast<std::int32_t>(kBandParams[b].gain);
            nd.wheel_param = kBandParams[b].q;
            nd.x = static_cast<float>(s.freq_hz);
            nd.y = static_cast<float>(s.gain_db);
            nd.active = s.gain_db != 0.0;
        }
        return n;
    }
};

const SteppedEqResponse kModel;

}  // namespace

const ResponseModel* stepped_eq_response() noexcept { return &kModel; }

}  // namespace sonora::native
