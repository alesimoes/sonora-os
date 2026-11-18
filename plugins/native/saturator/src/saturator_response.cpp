// SPDX-License-Identifier: GPL-3.0-or-later
//
// The saturator's static transfer curve and the harmonics it adds, as the
// editor draws them (ADR-0272, slice D): pure functions of a copy of the
// parameter values, built from the curves process() runs (saturator_curves.h).
//
// The wet path is f(drive * x) / drive, mixed with the dry signal:
//   y = x + mix * (wet - x)        (saturate mode; exciter mode adds the
//                                   same difference, so one formula serves)
// The transfer curve is the peak level out for a peak level in, with the
// tone shelf at 0 dB and the output gain left out (it moves the whole curve
// and the harmonics' ratios not at all). The exciter only drives the part
// above Focus; the graph shows the broadband case, a signal well above it.
// Harmonics are those of a sine at kHarmonicsRefDb before the curve, so the
// graph says what the setting does at a typical recording level.
#include <cmath>

#include "sonora/dsp/math.h"
#include "sonora/native/response_harmonics.h"
#include "sonora/native/saturator.h"
#include "saturator_curves.h"

namespace sonora::native {

namespace {

using namespace saturator;
using namespace saturator_curves;

template <class Curve>
double wet_peak(double a, double drive) noexcept {
    // The odd part of the curve: the peak of the fundamental's half cycles.
    return 0.5 * (Curve::f(a * drive) - Curve::f(-a * drive)) / drive;
}

double wet_peak(int shape, double a, double drive) noexcept {
    switch (shape) {
        case 1: return wet_peak<Warm>(a, drive);
        case 2: return wet_peak<Hard>(a, drive);
        default: return wet_peak<Soft>(a, drive);
    }
}

class SaturatorResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Harmonics; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        const double drive = dsp::db_to_gain(p.get(kDrive, 12.0f));
        const double mix = 0.01 * p.get(kMix, 100.0f);
        const int shape = static_cast<int>(std::lround(p.get(kShape, 0.0f)));
        for (std::uint32_t i = 0; i < n; ++i) {
            const double a = dsp::db_to_gain(in_db[i]);
            const double y = a + mix * (wet_peak(shape, a, drive) - a);
            out_db[i] = static_cast<float>(y > 1e-12 ? 20.0 * std::log10(y) : -120.0);
        }
    }

    void harmonics(const ParamSnapshot& p, float* db, std::uint32_t n) const noexcept override {
        const double drive = dsp::db_to_gain(p.get(kDrive, 12.0f));
        const double mix = 0.01 * p.get(kMix, 100.0f);
        const int shape = static_cast<int>(std::lround(p.get(kShape, 0.0f)));
        const double a = dsp::db_to_gain(kHarmonicsRefDb);
        double amp[1 + kHarmonicsCount];
        auto run = [&](auto f) noexcept {
            sine_harmonic_amplitudes([&](double x) noexcept { return f(x * drive); }, a, amp, 1 + kHarmonicsCount);
        };
        switch (shape) {
            case 1: run(Warm::f); break;
            case 2: run(Hard::f); break;
            default: run(Soft::f); break;
        }
        const double fundamental = a + mix * (amp[0] / drive - a);
        double scaled[kHarmonicsCount];
        for (std::uint32_t k = 0; k < kHarmonicsCount; ++k) scaled[k] = mix * amp[k + 1] / drive;
        harmonics_to_db(scaled, fundamental, db, n < kHarmonicsCount ? n : kHarmonicsCount);
    }
};

const SaturatorResponse kModel;

}  // namespace

const ResponseModel* saturator_response() noexcept { return &kModel; }

}  // namespace sonora::native
