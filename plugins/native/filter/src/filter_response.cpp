// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ladder's linear response (ADR-0272): the trapezoidal integrator is the
// bilinear transform of the analog one, so at f it is 1 / (1 + j z) with
// z = tan(pi f / rate) / g. A pure function of the parameter values.
#include <cmath>
#include <complex>

#include "ladder_core.h"
#include "sonora/native/filter.h"
#include "sonora/native/response.h"

namespace sonora::native {

namespace ladder {

std::uint32_t oversampling_factor(float quality) noexcept {
    static constexpr std::uint32_t kFactors[] = {2, 4, 8, 1};
    const long q = std::lround(quality);
    return kFactors[q < 0 ? 0 : (q > 3 ? 3 : q)];
}

std::complex<double> small_signal(double hz, double fs, std::uint32_t factor, double cutoff_hz, double resonance,
                                  int poles) noexcept {
    const double rate = fs * factor;
    const double z = std::tan(kPiValue * std::fmin(hz, 0.49 * rate) / rate) / g_of(cutoff_hz, rate);
    const std::complex<double> stage = 1.0 / std::complex<double>(1.0, z);
    const std::complex<double> two = stage * stage, four = two * two;
    const double k = feedback_of(resonance);
    return makeup_of(k) * (poles == 2 ? two : four) / (1.0 + k * four);
}

}  // namespace ladder

namespace {

using namespace ladder;

class FilterResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Frequency; }

    void frequency(const ParamSnapshot& p, double sample_rate, const float* hz, float* db, std::uint32_t n,
                   int) const noexcept override {
        const std::uint32_t factor = oversampling_factor(p.get(kQuality, 3.0f));
        const double cutoff = p.get(kCutoff, 1000.0f);
        const double resonance = p.get(kResonance, 20.0f);
        const int poles = p.get(kPoles, 1.0f) >= 0.5f ? 4 : 2;
        const double mix = 0.01 * p.get(kMix, 100.0f);
        const double output = p.get(kOutput, 0.0f);
        for (std::uint32_t i = 0; i < n; ++i) {
            const auto h = small_signal(hz[i], sample_rate, factor, cutoff, resonance, poles);
            const double mag = std::abs(1.0 + mix * (h - 1.0));
            db[i] = static_cast<float>(20.0 * std::log10(std::fmax(mag, 1e-6)) + output);
        }
    }
};

const FilterResponse kModel;

}  // namespace

const ResponseModel* filter_response() noexcept { return &kModel; }

}  // namespace sonora::native
