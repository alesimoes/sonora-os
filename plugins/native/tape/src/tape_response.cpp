// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tape's static transfer curve and the harmonics it adds, as the editor
// draws them (ADR-0272, slice D). The hysteresis is stateful and the
// pre-emphasis frequency dependent, so no closed form stands for it: the
// model runs the processor's own chain (record pre-emphasis, the
// Jiles-Atherton loop of common/dsp tape.h, its exact inverse, the head
// loss) on a steady sine, off the audio thread, so the graph cannot drift
// from the sound. Everything is on the stack: 3 periods of 192 samples.
//
// Reference: a 1 kHz sine at the 192 kHz of the 4x oversampled chain (192
// samples a period, so the DFT bins fall on the harmonics). Left out: the
// head bump (a low-frequency ripple of the playback head, away from 1 kHz at
// every speed) and the motion. The output gain is in the transfer curve, not
// in the harmonics (a ratio).
#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"
#include "sonora/dsp/tape.h"
#include "sonora/dsp/tape_voicing.h"
#include "sonora/native/response_harmonics.h"
#include "sonora/native/tape.h"

namespace sonora::native {

namespace {

using namespace tape;

constexpr std::uint32_t kPeriod = 192;
constexpr double kChainRate = 192000.0;  // 4 x 48 kHz: 1 kHz is 192 samples
constexpr std::uint32_t kWarmPeriods = 2;
constexpr std::uint32_t kPeriods = kWarmPeriods + 1;
constexpr std::uint32_t kBandLimitHarmonic = 24;  // 24 kHz at 1 kHz: the 4x chain's down filter
constexpr std::uint32_t kSubsteps = 4;  // standard quality

// One period of the processor's chain at an input peak of `a` (after drive),
// normalised so a small signal passes at unity, as tape.cpp's norm_ does. The
// voicing (Classic or Open, tape_voicing.h) is the parameter's: in Open the
// loop rests at the bias, and the period's mean, after the ceiling, stands for
// the DC blocker (a 3 Hz blocker needs far more than three periods to settle,
// and in steady state it removes exactly the mean).
void one_period(const ParamSnapshot& p, double a, double* out) noexcept {
    const long sp = std::lround(p.get(kSpeed, 1.0f)), eq = std::lround(p.get(kEq, 0.0f));
    const auto speed = static_cast<dsp::TapeSpeed>(sp < 0 ? 0 : (sp > 2 ? 2 : sp));
    const auto standard = static_cast<dsp::TapeEq>(eq < 0 ? 0 : (eq > 1 ? 1 : eq));
    const dsp::TapeVoicing v = dsp::tape_voicing_for(std::lround(p.get(kVoicing, 1.0f)));
    dsp::TapeHysteresis hyst;
    hyst.set_params(v.ja);
    hyst.set_max_substeps(kSubsteps);
    hyst.set_rest_field(v.bias);
    hyst.reset();
    dsp::OnePoleZero pre = dsp::design_matched_one_pole(
        1.0 / (dsp::kTwoPi * dsp::tape_eq_tau(speed, standard) * v.emphasis_scale), dsp::kTapePreemphasisLimitHz, kChainRate);
    dsp::OnePoleInverse de = dsp::invert(pre);
    dsp::OnePoleZero lp = dsp::design_matched_one_pole(0.0, dsp::tape_head_loss_corner_hz(speed), kChainRate);
    const double chi = v.open ? hyst.rest_susceptibility() : hyst.initial_susceptibility();
    const double norm = 1.0 / (chi * v.field_scale);
    const double rest_m = hyst.magnetisation();

    double x[kPeriods * kPeriod];
    for (std::uint32_t k = 0; k < kPeriods * kPeriod; ++k)
        x[k] = pre.tick(a * v.field_scale * std::sin(dsp::kTwoPi * double(k % kPeriod) / double(kPeriod))) + v.bias;
    hyst.run(x, kPeriods * kPeriod);
    for (std::uint32_t k = 0; k < kPeriods * kPeriod; ++k) x[k] = lp.tick(de.tick(x[k] - rest_m));
    double mean = 0.0;
    for (std::uint32_t k = 0; k < kPeriod; ++k) {
        const double y = x[kWarmPeriods * kPeriod + k] * norm;
        out[k] = v.open ? dsp::tape_soft_ceiling(y, v.ceiling) : y;
        mean += out[k];
    }
    if (!v.open) return;
    mean /= kPeriod;
    for (std::uint32_t k = 0; k < kPeriod; ++k) out[k] -= mean;
}

class TapeResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Harmonics; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        const double line_db = kLineupStepDb * std::lround(p.get(kLineup, 0.0f));
        const double drive_db = p.get(kDrive, 0.0f);
        const double link_db = p.get(kLink, 0.0f) >= 0.5f ? kLinkDriveDb - drive_db : 0.0;
        const double drive = dsp::db_to_gain(drive_db - line_db);
        const double output = dsp::db_to_gain(p.get(kOutput, 0.0f) + line_db + link_db);
        double y[kPeriod];
        for (std::uint32_t i = 0; i < n; ++i) {
            one_period(p, dsp::db_to_gain(in_db[i]) * drive, y);
            // The processor's down filter passes to about 24 kHz: a clipped
            // tone's peak includes the ringing of that band limit, 0.76 dB
            // over the ceiling at 30 ips, drive +24, 0 dBFS (measured).
            band_limit_period(y, kPeriod, kBandLimitHarmonic, y);
            const auto mm = std::minmax_element(y, y + kPeriod);
            const double peak = 0.5 * (*mm.second - *mm.first) * output;
            out_db[i] = static_cast<float>(peak > 1e-12 ? 20.0 * std::log10(peak) : -120.0);
        }
    }

    void harmonics(const ParamSnapshot& p, float* db, std::uint32_t n) const noexcept override {
        const double drive = dsp::db_to_gain(p.get(kDrive, 0.0f) - kLineupStepDb * std::lround(p.get(kLineup, 0.0f)));
        double y[kPeriod], amp[1 + kHarmonicsCount];
        one_period(p, dsp::db_to_gain(kHarmonicsRefDb) * drive, y);
        period_harmonic_amplitudes(y, kPeriod, amp, 1 + kHarmonicsCount);
        harmonics_to_db(amp + 1, amp[0], db, n < kHarmonicsCount ? n : kHarmonicsCount);
    }
};

const TapeResponse kModel;

}  // namespace

const ResponseModel* tape_response() noexcept { return &kModel; }

}  // namespace sonora::native
