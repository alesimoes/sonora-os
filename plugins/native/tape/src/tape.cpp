// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/tape.h"

#include <cmath>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/delay_line.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/oversampling.h"
#include "sonora/dsp/tape.h"
#include "sonora/dsp/tape_voicing.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace tape;

const char* const kSpeeds[] = {"7.5 in/s", "15 in/s", "30 in/s"};
const char* const kEqs[] = {"NAB", "IEC"};
const char* const kOffOn[] = {"off", "on"};
const char* const kQualities[] = {"eco (2x)", "standard (4x)", "high (8x)", "off (no latency)"};
const char* const kVoicings[] = {"classic", "open"};
const char* const kLineups[] = {"-18 dBFS", "-15 dBFS", "-12 dBFS", "-9 dBFS"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"drive", "Drive", Unit::Decibel, Taper::Linear, -12.0f, 24.0f, 6.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"output", "Output", Unit::Decibel, Taper::Linear, -24.0f, 12.0f, -6.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"speed", "Speed", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 1.0f, 0.0f, false, false, true, "%.0f", kSpeeds, 3},
    {"eq", "EQ standard", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kEqs, 2},
    {"bump", "Head bump", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 50.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"motion", "Motion", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kOffOn, 2},
    {"wow", "Wow", Unit::Percent, Taper::Linear, 0.0f, static_cast<float>(kWowMaxPercent), 0.05f, 20.0f, true, false, false, "%.3f %%", nullptr, 0},
    {"flutter", "Flutter", Unit::Percent, Taper::Linear, 0.0f, static_cast<float>(kFlutterMaxPercent), 0.03f, 20.0f, true, false, false, "%.3f %%", nullptr, 0},
    {"quality", "Quality", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 1.0f, 0.0f, false, true, false, "%.0f", kQualities, 4,
     3.0f},
    // Appended (ADR-0369): a session saved without it was made with the
    // Classic model and keeps it; a new instance opens in Open.
    {"voicing", "Voicing", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, true, false, "%.0f", kVoicings, 2,
     0.0f},
    // Appended, both at what a session without them did.
    {"lineup", "Line-up (0 VU)", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 0.0f, 0.0f, false, false, true, "%.0f", kLineups, 4},
    {"link", "Drive/output link", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kOffOn, 2},
};

const Descriptor kDesc = {"org.sonora.tape", "AS Tape", "Distortion", 1, kParams, kParamCount, 1, 2, false};

// The delay that holds the motion's swing: both sines at their maxima
// (peak speed deviation / (2 pi f), in seconds), and a margin for the
// interpolator.
constexpr double kMotionSwingS = kWowMaxPercent * 0.01 / (dsp::kTwoPi * kWowHz) +
                                 kFlutterMaxPercent * 0.01 / (dsp::kTwoPi * kFlutterHz);
constexpr std::uint32_t kMotionMargin = 3;
// The hysteresis' substeps per oversampled sample, at most, per quality.
// Eco takes one, which is what holds it to CPU class B (a second costs
// about as much as the first, on every sample of a hot input); standard
// and high take up to four, which keeps their integrator error under the
// reference bar at every tone the suite plays (brain/research/
// native-tape-n2.md, "CPU class B").
constexpr std::uint32_t kSubsteps[] = {1, 4, 4, 4};
// Which of Open's three tunings ships (tape_voicing.h); ADR-0369.
constexpr int kOpenVariant = dsp::kTapeOpenDefaultVariant;

// What the editor draws (ui_hints.h): the input and output levels (the live
// dot on the transfer curve), the static transfer curve and the harmonics
// bars; the host's control thread writes both from the ResponseModel
// (ADR-0272), never process().
const MeterDecl kMeters[] = {kInputMeter, kOutputMeter};
const CurveDecl kCurves[] = {
    {"transfer", "Transfer curve", "dB", "dB", 128, false, -60.0f, 0.0f, -60.0f, 6.0f},
    {"harmonics", "Harmonics 2 to 8", "harmonic", "dB", 7, false, 2.0f, 8.0f, -90.0f, 0.0f},
};
const ParamHint kHints[] = {
    {"drive", "Record", Widget::Knob, "transfer"},
    {"output", "Output", Widget::Knob, "transfer"},
    {"speed", "Record", Widget::Choice, "transfer"},
    {"eq", "Record", Widget::Choice, "transfer"},
    {"bump", "Playback", Widget::Knob, nullptr},
    {"motion", "Motion", Widget::Switch, nullptr},
    {"wow", "Motion", Widget::Knob, nullptr},
    {"flutter", "Motion", Widget::Knob, nullptr},
    {"quality", "Output", Widget::Choice, nullptr},
    {"voicing", "Record", Widget::Choice, "transfer"},
    {"lineup", "Record", Widget::Choice, "transfer"},
    {"link", "Output", Widget::Switch, "transfer"},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 2, kCurves, 2};

class Tape final : public ProcessorBase {
public:
    Tape() : ProcessorBase(kDesc) { publish_levels(0, 1); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }
    const ResponseModel* response() const noexcept override { return tape_response(); }

protected:
    bool on_prepare() override {
        long q = std::lround(value(kQuality));
        q = q < 0 ? 0 : (q > 3 ? 3 : q);
        factor_ = kFactors[q];
        const std::uint32_t chs = channels();
        const double passband = std::fmin(0.4535, 20000.0 / sample_rate());
        if (!os_.prepare(factor_, chs, max_frames(), passband)) return false;
        const double os_rate = sample_rate() * factor_;
        voicing_ = dsp::tape_voicing_for(std::lround(value(kVoicing)), kOpenVariant);
        for (int s = 0; s < 3; ++s) {
            const auto speed = static_cast<dsp::TapeSpeed>(s);
            lp_[s] = dsp::design_matched_one_pole(0.0, dsp::tape_head_loss_corner_hz(speed), os_rate);
            dsp::FilterSpec bp;
            bp.shape = dsp::Shape::BandPass;
            bp.freq_hz = dsp::tape_bump_hz(speed);
            bp.q = dsp::kTapeBumpQ;
            bump_bp_[s] = dsp::design_matched(bp, sample_rate());
            for (int e = 0; e < 2; ++e) {
                const double tau = dsp::tape_eq_tau(speed, static_cast<dsp::TapeEq>(e));
                pre_[s][e] = dsp::design_matched_one_pole(1.0 / (dsp::kTwoPi * tau * voicing_.emphasis_scale),
                                                          dsp::kTapePreemphasisLimitHz, os_rate);
            }
        }
        for (auto& h : hyst_) {
            h.set_params(voicing_.ja);
            h.set_max_substeps(kSubsteps[q]);
            h.set_rest_field(voicing_.bias);
            h.reset();
        }
        // Unity small-signal gain: what a tiny input makes, divided out (at
        // the working point in Open, where the slope is the biased one).
        const double chi = voicing_.open ? hyst_[0].rest_susceptibility() : hyst_[0].initial_susceptibility();
        norm_ = 1.0 / (chi * voicing_.field_scale);
        rest_m_ = hyst_[0].magnetisation();
        for (auto& d : dc_) d.design(voicing_.dc_hz > 0.0 ? voicing_.dc_hz : 1.0, os_rate);
        motion_ = value(kMotion) >= 0.5f;
        motion_delay_ = motion_ ? static_cast<std::uint32_t>(std::ceil(kMotionSwingS * sample_rate())) + kMotionMargin : 0;
        latency_ = os_.latency() + motion_delay_;
        set_latency(latency_);
        if (motion_) {
            // The read sits at the centre plus or minus the swing, and the
            // centre is the swing: twice the swing back, not once.
            for (auto& l : line_) l.prepare(2 * motion_delay_ + 4);
        }
        scaled_.assign(max_frames(), 0.0f);
        wet_.assign(max_frames(), 0.0f);
        drive_.assign(max_frames(), 0.0);
        post_.assign(max_frames(), 0.0);
        bump_.assign(max_frames(), 0.0);
        tau_.assign(max_frames(), 0.0);
        speed_ = -1;
        select(1, 0);
        return true;
    }

    void on_reset() noexcept override {
        os_.reset();
        for (auto& h : hyst_) h.reset();
        for (auto& d : dc_) d.reset();
        for (auto& f : pre_state_) f.reset();
        for (auto& f : de_state_) f.reset();
        for (auto& f : lp_state_) f.reset();
        for (auto& b : bump_state_) b.reset();
        if (motion_) {
            for (auto& l : line_) l.reset();
        }
        wow_phase_ = 0.0;
        flutter_phase_ = 0.0;
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const long sp = std::lround(value(kSpeed)), eq = std::lround(value(kEq));
        select(static_cast<int>(sp < 0 ? 0 : (sp > 2 ? 2 : sp)), static_cast<int>(eq < 0 ? 0 : (eq > 1 ? 1 : eq)));
        const double bump_gain = dsp::db_to_gain(dsp::kTapeBumpMaxDb) - 1.0;
        const double fs = sample_rate();
        const double wow_inc = tape::kWowHz / fs, flutter_inc = tape::kFlutterHz / fs;
        // A parameter that is not moving gives the same value every sample:
        // its gain once per block, the same bits as once per sample.
        auto gains = [frames](ParamSmoother& sm, double* dst, auto&& f) noexcept {
            if (sm.moving()) {
                for (std::uint32_t k = 0; k < frames; ++k) dst[k] = f(sm.next());
            } else {
                const double g = f(sm.next());
                for (std::uint32_t k = 0; k < frames; ++k) dst[k] = g;
            }
        };
        const double line_db = tape::kLineupStepDb * std::lround(value(kLineup));
        gains(smoother(kDrive), drive_.data(),
              [this, line_db](double v) noexcept { return dsp::db_to_gain(v - line_db) * voicing_.field_scale; });
        // Classic scales the output by the small-signal normalisation here;
        // Open applies it ahead of its ceiling (the ceiling is in output units).
        const double post_norm = voicing_.open ? 1.0 : norm_;
        gains(smoother(kOutput), post_.data(),
              [post_norm, line_db](double v) noexcept { return post_norm * dsp::db_to_gain(v + line_db); });
        if (value(kLink) >= 0.5f) {
            // Sample by sample against the gain the drive really has.
            const double ref = dsp::db_to_gain(tape::kLinkDriveDb - line_db) * voicing_.field_scale;
            for (std::uint32_t k = 0; k < frames; ++k) post_[k] *= ref / drive_[k];
        }
        gains(smoother(kBump), bump_.data(), [bump_gain](double v) noexcept { return bump_gain * 0.01 * v; });
        for (std::uint32_t k = 0; motion_ && k < frames; ++k) {
            // Delay in samples: the integral of the speed deviation,
            // eps / (2 pi f) in seconds for a sine of peak eps.
            const double wow = 0.01 * smoother(kWow).next() * fs / (dsp::kTwoPi * tape::kWowHz);
            const double flt = 0.01 * smoother(kFlutter).next() * fs / (dsp::kTwoPi * tape::kFlutterHz);
            tau_[k] = wow * std::sin(dsp::kTwoPi * wow_phase_) + flt * std::sin(dsp::kTwoPi * flutter_phase_);
            wow_phase_ += wow_inc;
            if (wow_phase_ >= 1.0) wow_phase_ -= 1.0;
            flutter_phase_ += flutter_inc;
            if (flutter_phase_ >= 1.0) flutter_phase_ -= 1.0;
        }
        const std::uint32_t chs = channels();
        const std::uint32_t n = frames * factor_;
        double* x[2] = {nullptr, nullptr};
        for (std::uint32_t c = 0; c < chs; ++c) {
            for (std::uint32_t k = 0; k < frames; ++k) scaled_[k] = static_cast<float>(in[c][k] * drive_[k]);
            x[c] = os_.up(c, scaled_.data(), frames);
        }
        // The hysteresis of the two channels in lockstep, in the lanes of
        // one register (common/dsp tape_run_pair), with the same bits as
        // one channel alone; the linear filters around it in their own
        // passes.
        for (std::uint32_t c = 0; c < chs; ++c) {
            double* xc = x[c];
            for (std::uint32_t i = 0; i < n; ++i) xc[i] = pre_state_[c].tick(xc[i]);
            if (voicing_.open)
                for (std::uint32_t i = 0; i < n; ++i) xc[i] += voicing_.bias;
        }
        if (chs == 2) {
            dsp::tape_run_pair(hyst_[0], hyst_[1], x[0], x[1], n);
        } else {
            for (std::uint32_t c = 0; c < chs; ++c) hyst_[c].run(x[c], n);
        }
        for (std::uint32_t c = 0; c < chs; ++c) {
            double* xc = x[c];
            if (voicing_.open) {
                open_tail(c, xc, n);
            } else {
                for (std::uint32_t i = 0; i < n; ++i) xc[i] = lp_state_[c].tick(de_state_[c].tick(xc[i]));
            }
        }
        for (std::uint32_t c = 0; c < chs; ++c) {
            os_.down(c, wet_.data(), frames);
            dsp::BiquadState& bp = bump_state_[c];
            for (std::uint32_t k = 0; k < frames; ++k) {
                const double w = wet_[k];
                double y = w + bump_[k] * bp.tick(bump_bp_[speed_], w);
                if (motion_) {
                    line_[c].push(static_cast<float>(y));
                    y = line_[c].read_lagrange3(static_cast<double>(motion_delay_) + tau_[k]);
                }
                out[c][k] = static_cast<float>(y * post_[k]);
            }
        }
    }

private:
    // Open's way out of the loop: the rest magnetisation off, the exact
    // de-emphasis and the head loss as in Classic, the small-signal
    // normalisation, the ceiling, and last the DC blocker: the bias and an
    // asymmetric ceiling both leave a mean, and only a blocker behind them
    // takes it all (measured: 9e-3 FS with the blocker ahead of the ceiling).
    // Per channel, state only.
    void open_tail(std::uint32_t c, double* xc, std::uint32_t n) noexcept SONORA_RT {
        for (std::uint32_t i = 0; i < n; ++i) {
            const double v = lp_state_[c].tick(de_state_[c].tick(xc[i] - rest_m_));
            xc[i] = dc_[c].tick(dsp::tape_soft_ceiling(norm_ * v, voicing_.ceiling));
        }
    }

    // Moves the filters to a speed and an EQ standard. The states carry
    // over; the base fades the output around the change (declick).
    void select(int speed, int eq) noexcept SONORA_RT {
        if (speed == speed_ && eq == eq_) return;
        speed_ = speed;
        eq_ = eq;
        const dsp::OnePoleZero& pre = pre_[speed][eq];
        const dsp::OnePoleZero& lp = lp_[speed];
        for (std::uint32_t c = 0; c < 2; ++c) {
            carry(pre_state_[c], pre);
            de_state_[c].ib0 = 1.0 / pre.b0;
            de_state_[c].b1 = pre.b1;
            de_state_[c].p = pre.p;
            carry(lp_state_[c], lp);
        }
    }
    static void carry(dsp::OnePoleZero& st, const dsp::OnePoleZero& c) noexcept {
        st.b0 = c.b0;
        st.b1 = c.b1;
        st.p = c.p;
    }

    dsp::Oversampler os_;
    dsp::TapeHysteresis hyst_[2];
    dsp::OnePoleZero pre_[3][2], lp_[3];
    dsp::BiquadCoeffs bump_bp_[3];
    dsp::OnePoleZero pre_state_[2], lp_state_[2];
    dsp::OnePoleInverse de_state_[2];
    dsp::BiquadState bump_state_[2];
    dsp::TapeDcBlocker dc_[2];
    dsp::TapeVoicing voicing_;
    double rest_m_ = 0.0;
    dsp::DelayLine line_[2];
    int speed_ = -1, eq_ = -1;
    bool motion_ = false;
    std::uint32_t factor_ = 4, latency_ = 0, motion_delay_ = 0;
    double norm_ = 1.0;
    double wow_phase_ = 0.0, flutter_phase_ = 0.0;
    std::vector<float> scaled_, wet_;
    std::vector<double> drive_, post_, bump_, tau_;
};

}  // namespace

std::unique_ptr<Processor> make_tape() { return std::make_unique<Tape>(); }

}  // namespace sonora::native
