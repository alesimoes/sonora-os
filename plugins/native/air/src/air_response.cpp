// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Air's analytic response (ADR-0272): the sections process() runs, at the
// session rate, from a copy of the knobs. frequency() bands: 0..3 the bells
// (10, 40, 160, 650 Hz), 4 the 2.5 kHz shelf, 5 the air shelf.
#include <cmath>
#include <complex>

#include "air_bands.h"
#include "air_shelf.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/native/air.h"
#include "sonora/native/response.h"

namespace sonora::native {

namespace {

using namespace air;

constexpr std::uint32_t kGains[kBands] = {kG10, kG40, kG160, kG650, kG2k5, kAir};

double air_hz(const ParamSnapshot& p) noexcept {
    return kAirFreqs[dsp::clamp(static_cast<int>(std::lround(p.get(kAirFreq, 2.0f))), 0, kAirFreqCount - 1)];
}

double q_of(const ParamSnapshot& p, int b) noexcept {
    const bool low = b < kBells;
    const bool manual = p.get(low ? kLowLaw : kHighLaw, 0.0f) >= 0.5f;
    return section_q(b, manual ? 1.0 : 0.0, p.get(low ? kLowQ : kHighQ, 0.6f));
}

class AirResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Frequency; }
    bool spectrum() const noexcept override { return true; }
    std::uint32_t bands(const ParamSnapshot&) const noexcept override { return kBands; }

    void frequency(const ParamSnapshot& p, double sample_rate, const float* hz, float* db, std::uint32_t n,
                   int band) const noexcept override {
        const double fs = sample_rate > 0.0 ? sample_rate : 48000.0;
        ShelfDesigner shelves;
        shelves.prepare(fs);
        const bool all = band < 0;
        dsp::BiquadCoeffs c[kBands];
        for (int b = 0; b < kBands; ++b)
            if (all || b == band) c[b] = section(b, p.get(kGains[b], 0.0f), q_of(p, b), air_hz(p), fs, shelves);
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
            const bool low = b < kBells;
            GraphNode& nd = out[n++];
            nd = GraphNode{};
            nd.band = b;
            nd.x_param = b == kBands - 1 ? static_cast<std::int32_t>(kAirFreq) : -1;
            nd.y_param = static_cast<std::int32_t>(kGains[b]);
            // The wheel moves a Q only while its law is Manual.
            const bool manual = p.get(low ? kLowLaw : kHighLaw, 0.0f) >= 0.5f;
            nd.wheel_param = manual ? static_cast<std::int32_t>(low ? kLowQ : kHighQ) : -1;
            nd.bypass_param = -1;
            nd.x = static_cast<float>(b == kBands - 1 ? air_hz(p) : kBandHz[b]);
            nd.y = p.get(kGains[b], 0.0f);
            nd.active = nd.y != 0.0f;
        }
        return n;
    }
};

const AirResponse kModel;

}  // namespace

const ResponseModel* air_response() noexcept { return &kModel; }

}  // namespace sonora::native
