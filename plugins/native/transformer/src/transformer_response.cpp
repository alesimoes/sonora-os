// SPDX-License-Identifier: GPL-3.0-or-later
//
// The transformer's static transfer curve and the harmonics its core adds,
// as the editor draws them (ADR-0272, slice D). The core's Jiles-Atherton
// loop has memory, so the model runs the processor's own circuit (common/dsp
// OutputStage, the same constants: transformer_core.h) on a steady sine, off
// the audio thread. The OutputStage is a plain object of arrays, so it lives
// on the stack; its prepare() allocates nothing.
//
// Reference: a 60 Hz sine, where the flux V / (2 pi f) is largest for the
// level (a core saturates on bass first, transformer.h), stepped at 12 kHz:
// 200 samples a period, so the DFT bins fall on the harmonics, and the core
// (which has no oversampling in the processor either) is solved to the same
// physics at a fifth of the cost. Two periods settle the loop, the third is
// read. The transfer curve is the peak out per peak in at the same
// frequency, with the output gain; the harmonics are a ratio.
#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"
#include "sonora/dsp/transformer.h"
#include "sonora/native/response_harmonics.h"
#include "sonora/native/transformer.h"
#include "transformer_core.h"

namespace sonora::native {

namespace {

using namespace transformer;

constexpr double kRefHz = 60.0;
constexpr double kModelRate = 12000.0;
constexpr std::uint32_t kPeriod = 200;  // kModelRate / kRefHz
constexpr std::uint32_t kWarmPeriods = 2;

// One steady period of the stage output at an input peak of `a` (after
// drive), in the stage's own unit (the processor divides drive out after).
// False when the stage cannot be built (a non-physical core cannot be
// chosen, but the model never trusts that).
bool one_period(const ParamSnapshot& p, double a, double* out) noexcept {
    const long c = std::lround(p.get(kCore, 1.0f));
    const CoreSpec& spec = kCores[c < 0 ? 0 : (c > 2 ? 2 : c)];
    dsp::OutputStage stage;
    if (!stage.prepare(kModelRate, 1, transformer_core::circuit(),
                       transformer_core::core_params(spec, transformer_core::r_parallel(), p.get(kKnee, 0.0f) >= 0.5f), 1)) {
        std::fill(out, out + kPeriod, 0.0);
        return false;
    }
    settled_sine_period(
        [&stage](double x) noexcept {
            double y = 0.0;
            stage.tick(&x, &y);
            return y;
        },
        a, kPeriod, kWarmPeriods, out);
    return true;
}

// The dry sine mixed back, in the stage's unit.
void blend(double* y, double a, double mix) noexcept {
    if (mix == 1.0) return;
    for (std::uint32_t k = 0; k < kPeriod; ++k) {
        const double dry = a * std::sin(dsp::kTwoPi * static_cast<double>(k) / static_cast<double>(kPeriod));
        y[k] = dry + mix * (y[k] - dry);
    }
}

class TransformerResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Harmonics; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        const double drive = dsp::db_to_gain(p.get(kDrive, 6.0f));
        const double post = dsp::db_to_gain(p.get(kOutput, 0.0f)) / drive;
        const double mix = 0.01 * p.get(kMix, 100.0f);
        double y[kPeriod];
        for (std::uint32_t i = 0; i < n; ++i) {
            const double a = dsp::db_to_gain(in_db[i]) * drive;
            one_period(p, a, y);
            blend(y, a, mix);
            const auto mm = std::minmax_element(y, y + kPeriod);
            const double peak = 0.5 * (*mm.second - *mm.first) * post;
            out_db[i] = static_cast<float>(peak > 1e-12 ? 20.0 * std::log10(peak) : -120.0);
        }
    }

    void harmonics(const ParamSnapshot& p, float* db, std::uint32_t n) const noexcept override {
        const double drive = dsp::db_to_gain(p.get(kDrive, 6.0f));
        double y[kPeriod], amp[1 + kHarmonicsCount];
        const double a = dsp::db_to_gain(kHarmonicsRefDb) * drive;
        one_period(p, a, y);
        blend(y, a, 0.01 * p.get(kMix, 100.0f));
        period_harmonic_amplitudes(y, kPeriod, amp, 1 + kHarmonicsCount);
        harmonics_to_db(amp + 1, amp[0], db, n < kHarmonicsCount ? n : kHarmonicsCount);
    }
};

const TransformerResponse kModel;

}  // namespace

const ResponseModel* transformer_response() noexcept { return &kModel; }

}  // namespace sonora::native
