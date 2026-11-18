// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tube's static transfer curve and the harmonics it adds, as the editor
// draws them (ADR-0272, slice D). The graph is the stage's mid-band, quasi-
// static behaviour, solved from the same device law the processor runs
// (Dempwolf and Zoelzer, DAFx-11, equations 10 to 12; common/dsp triode.h
// triode_currents) and the same circuit constants (TriodeStageCircuit):
//
// - the operating point is the DC solution with the grid at 0 V, the
//   cathode at Ik Rk, and the plate through Rplate (one scalar root);
// - for a signal the coupling capacitors pass and the cathode bypass holds
//   the cathode, so the plate sees an AC load of Rplate || Rload and the
//   grid sees vin on top of its bias: Ip = I(Vgk, Vpk) with Vpk the
//   operating Vpk less the change of Ip times that load (one scalar root,
//   bracketed, so it converges for any input);
// - the output is the plate swing, inverted back and divided by the small-
//   signal gain, which is how tube.cpp normalises (norm_).
//
// What it leaves out, and the match test shows where it matters: grid
// current and the bias shift it makes through the coupling capacitor
// (blocking, a loud-input effect), the Miller roll-off (a high-frequency
// one), the output transformer and sag (0 % by default), noise and hum. At
// the default drive and below the harmonics agree with the processor to
// within the test's tolerance; far into grid current the processor makes
// more distortion than the graph says.
//
// Drive is volts at the stage per unit of full scale; auto level divides it
// out after. Everything is scalar and on the stack.
#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"
#include "sonora/dsp/triode.h"
#include "sonora/native/response_harmonics.h"
#include "sonora/native/tube.h"

namespace sonora::native {

namespace {

using namespace tube;

constexpr int kBisections = 52;

class StaticStage {
public:
    StaticStage() noexcept {
        const double rp = c_.r_plate, rk = c_.r_cathode;
        double lo = 0.0, hi = c_.supply_v / (rp + rk);
        for (int i = 0; i < kBisections; ++i) {
            const double ik = 0.5 * (lo + hi);
            const double ip = plate(-ik * rk, c_.supply_v - ik * (rp + rk));
            (ip > ik ? lo : hi) = ik;
        }
        ip_op_ = 0.5 * (lo + hi);
        vgk_op_ = -ip_op_ * rk;
        vpk_op_ = c_.supply_v - ip_op_ * (rp + rk);
        r_ac_ = rp * c_.r_load / (rp + c_.r_load);
        // The small-signal gain by a 1 mV step, in the same solve.
        gain_ = std::fabs(swing(1e-3) / 1e-3);
    }

    // The plate swing for an input of `vin` volts, inverted back and divided
    // by the small-signal gain: positive in, positive out, unity slope at 0.
    double out(double vin) const noexcept { return -swing(vin) / gain_; }

private:
    double plate(double vgk, double vpk) const noexcept {
        return dsp::triode_currents(dsp::TriodeLaw::Dempwolf, dev_, vgk, vpk).ip;
    }
    // The plate voltage change for an input of vin.
    double swing(double vin) const noexcept {
        // Ip lies between cut-off and the plate reaching 0 V.
        double lo = 0.0, hi = ip_op_ + vpk_op_ / r_ac_;
        const double vgk = vgk_op_ + vin;
        for (int i = 0; i < kBisections; ++i) {
            const double ip = 0.5 * (lo + hi);
            const double vpk = vpk_op_ - (ip - ip_op_) * r_ac_;
            (plate(vgk, vpk) > ip ? lo : hi) = ip;
        }
        return -(0.5 * (lo + hi) - ip_op_) * r_ac_;
    }

    dsp::TriodeStageCircuit c_;
    dsp::TriodeDevice dev_;
    double ip_op_ = 0.0, vgk_op_ = 0.0, vpk_op_ = 0.0, r_ac_ = 1.0, gain_ = 1.0;
};

class TubeResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Harmonics; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        const StaticStage stage;
        const double drive = dsp::db_to_gain(p.get(kDrive, 6.0f));
        const double wet_scale = wet_gain(p, drive);
        const double mix = 0.01 * p.get(kMix, 100.0f);
        for (std::uint32_t i = 0; i < n; ++i) {
            const double a = dsp::db_to_gain(in_db[i]);
            const double v = a * drive;
            const double wet = 0.5 * (stage.out(v) - stage.out(-v)) * wet_scale;
            const double y = a + mix * (wet - a);
            out_db[i] = static_cast<float>(y > 1e-12 ? 20.0 * std::log10(y) : -120.0);
        }
    }

    void harmonics(const ParamSnapshot& p, float* db, std::uint32_t n) const noexcept override {
        const StaticStage stage;
        const double drive = dsp::db_to_gain(p.get(kDrive, 6.0f));
        const double wet_scale = wet_gain(p, drive);
        const double mix = 0.01 * p.get(kMix, 100.0f);
        const double a = dsp::db_to_gain(kHarmonicsRefDb);
        double amp[1 + kHarmonicsCount];
        sine_harmonic_amplitudes([&stage](double v) noexcept { return stage.out(v); }, a * drive, amp, 1 + kHarmonicsCount);
        const double fundamental = a + mix * (amp[0] * wet_scale - a);
        double scaled[kHarmonicsCount];
        for (std::uint32_t k = 0; k < kHarmonicsCount; ++k) scaled[k] = mix * amp[k + 1] * wet_scale;
        harmonics_to_db(scaled, fundamental, db, n < kHarmonicsCount ? n : kHarmonicsCount);
    }

private:
    // The wet path's gain after the stage: output level, and the drive taken
    // out again when auto level is on.
    static double wet_gain(const ParamSnapshot& p, double drive) noexcept {
        const double level = dsp::db_to_gain(p.get(kOutput, 0.0f));
        return p.get(kAutoLevel, 1.0f) >= 0.5f ? level / drive : level;
    }
};

const TubeResponse kModel;

}  // namespace

const ResponseModel* tube_response() noexcept { return &kModel; }

}  // namespace sonora::native
