// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/sub.h"

#include <cmath>
#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/denormals.h"
#include "sonora/dsp/math.h"
#include "kick.h"
#include "sonora/native/processor_base.h"
#include "sub_osc.h"
#include "sub_tracker.h"

namespace sonora::native {

namespace {

using namespace sub;

const char* const kOffOn[] = {"off", "on"};
const char* const kRanges[] = {"Tight 60-90", "Normal 60-125", "Wide 45-160"};
const char* const kModes[] = {"bass", "kick"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"amount", "Amount", Unit::Decibel, Taper::Linear, -24.0f, 6.0f, -6.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"range", "Range", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 1.0f, 0.0f, false, false, true, "%.0f", kRanges, 3},
    {"lowpass", "Low-pass", Unit::Hertz, Taper::Log, 30.0f, 120.0f, 80.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"listen", "Listen", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kOffOn, 2},
    // Appended: a state without them is Bass, what it was made with.
    {"mode", "Mode", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kModes, 2},
    {"kick_freq", "Kick tune", Unit::Hertz, Taper::Log, 35.0f, 70.0f, 50.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"kick_decay", "Kick decay", Unit::Milliseconds, Taper::Log, 40.0f, 400.0f, 150.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
};

const Descriptor kDesc = {"org.sonora.sub", "AS Sub", "Filter", 1, kParams, kParamCount, 1, 2, false};

constexpr std::uint32_t kControl = 16;
constexpr double kEnvTau = 0.010;   // band amplitude follower
constexpr double kFadeSeconds = 0.020;
constexpr double kMaxComp = 4.0;    // +12 dB, never more

struct Band {
    double lo, hi;
};
constexpr Band kBands[3] = {{60.0, 90.0}, {60.0, 125.0}, {45.0, 160.0}};
// Kick mode listens for the hit over the whole body of a bass drum.
constexpr Band kKickBand = {30.0, 150.0};

constexpr std::uint32_t kMeterIn = 0, kMeterOut = 1, kMeterTrack = 2, kMeterSub = 3;
const MeterDecl kMeters[] = {
    kInputMeter, kOutputMeter,
    {"track_hz", "Tracking", "Hz", MeterKind::Other, 0.0f, 200.0f},
    {"sub_db", "Sub level", "dB", MeterKind::Other, -60.0f, 6.0f},
};
const ParamHint kHints[] = {
    {"mode", "Sub", Widget::Choice, nullptr},
    {"range", "Sub", Widget::Choice, nullptr},
    {"amount", "Sub", Widget::Knob, nullptr},
    {"lowpass", "Sub", Widget::Knob, nullptr},
    {"mix", "Output", Widget::Knob, nullptr},
    {"listen", "Output", Widget::Switch, nullptr},
    {"kick_freq", "Kick", Widget::Knob, nullptr},
    {"kick_decay", "Kick", Widget::Knob, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 4, nullptr, 0};

// Fourth-order Butterworth as two matched sections.
void design_pair(bool high_pass, double f, double fs, dsp::BiquadCoeffs* out) noexcept {
    dsp::FilterSpec spec[5];
    const int n = dsp::butterworth_sections(4, high_pass, f, spec);
    for (int i = 0; i < n && i < 2; ++i) out[i] = dsp::design_matched(spec[i], fs);
}

class Sub final : public ProcessorBase {
public:
    Sub() : ProcessorBase(kDesc) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }

protected:
    void on_publish(Telemetry& t) noexcept override {
        const double hz = kick_mode_ ? (kick_.sounding() ? smoother(kKickFreq).current() : 0.0)
                                     : (tracker_.locked() ? tracker_.band_hz() : 0.0);
        t.meter(kMeterTrack, static_cast<float>(hz));
        const double db = sub_peak_ > 1e-6 ? 20.0 * std::log10(sub_peak_) : -120.0;
        t.meter(kMeterSub, static_cast<float>(db));
        sub_peak_ = 0.0;
    }

    bool on_prepare() override {
        const double fs = sample_rate();
        osc_.prepare(fs);
        kick_.prepare(fs);
        set_kick();
        env_a_ = 1.0 - std::exp(-1.0 / (kEnvTau * fs));
        fade_step_ = 1.0 / (kFadeSeconds * fs);
        design_band();
        design_lowpass();
        clear_state();
        amount_gain_ = dsp::db_to_gain(smoother(kAmount).current());
        mix_gain_ = smoother(kMix).current() * 0.01;
        return true;
    }

    void on_reset() noexcept override { clear_state(); }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (index == kRange) {
            design_band();
            for (auto& s : hp_) s.reset();
            for (auto& s : lp_) s.reset();
        }
        // The other generator starts from silence: nothing of one carries over.
        if (index == kMode) {
            design_band();
            clear_state();
        }
        if (jump && (index == kKickFreq || index == kKickDecay)) set_kick();
        if (index == kLowpass && jump) design_lowpass();
        if (jump && index == kAmount) amount_gain_ = dsp::db_to_gain(smoother(kAmount).current());
        if (jump && index == kMix) mix_gain_ = smoother(kMix).current() * 0.01;
    }

    void render(const float* const* in, float* const* out, const float* const*,
                std::uint32_t, std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const bool listen = value(kListen) >= 0.5f;
        for (std::uint32_t pos = 0; pos < frames; pos += kControl) {
            const std::uint32_t m = frames - pos < kControl ? frames - pos : kControl;
            double amt_end = amount_gain_, mix_end = mix_gain_;
            if (smoother(kAmount).moving()) amt_end = dsp::db_to_gain(smoother(kAmount).advance(m));
            else smoother(kAmount).advance(m);
            if (smoother(kMix).moving()) mix_end = smoother(kMix).advance(m) * 0.01;
            else smoother(kMix).advance(m);
            if (smoother(kLowpass).moving()) {
                smoother(kLowpass).advance(m);
                design_lowpass();
            } else {
                smoother(kLowpass).advance(m);
            }
            const bool kick_moving = smoother(kKickFreq).moving() || smoother(kKickDecay).moving();
            smoother(kKickFreq).advance(m);
            smoother(kKickDecay).advance(m);
            if (kick_moving) set_kick();
            const double amt_step = (amt_end - amount_gain_) / static_cast<double>(m);
            const double mix_step = (mix_end - mix_gain_) / static_cast<double>(m);
            for (std::uint32_t i = 0; i < m; ++i) {
                const std::uint32_t k = pos + i;
                amount_gain_ += amt_step;
                mix_gain_ += mix_step;
                const double sub = sub_sample(mono_input(in, chs, k));
                if (sub > sub_peak_) sub_peak_ = sub;
                if (-sub > sub_peak_) sub_peak_ = -sub;
                for (std::uint32_t c = 0; c < chs; ++c) {
                    const double y = listen ? sub : in[c][k] + mix_gain_ * sub;
                    out[c][k] = static_cast<float>(y);
                }
            }
            amount_gain_ = amt_end;
            mix_gain_ = mix_end;
        }
    }

private:
    static double mono_input(const float* const* in, std::uint32_t chs, std::uint32_t k) noexcept {
        return chs > 1 ? 0.5 * (static_cast<double>(in[0][k]) + static_cast<double>(in[1][k]))
                       : static_cast<double>(in[0][k]);
    }

    // One sample of the sub signal: band, track, oscillate, scale, low-pass,
    // gate. The gate comes after the low-pass so that when it closes the
    // output is exactly zero, not a filter's ringing.
    double sub_sample(double x) noexcept {
        double b = x;
        for (int i = 0; i < 2; ++i) b = hp_[i].tick(hp_c_[i], b);
        for (int i = 0; i < 2; ++i) b = lp_[i].tick(lp_c_[i], b);
        double s = kick_mode_ ? kick_sample(b) : tracked_sample(b);
        for (int i = 0; i < 2; ++i) s = sub_lp_[i].tick(sub_lp_c_[i], s);
        const bool playing = kick_mode_ ? kick_.sounding() : tracker_.locked() && tracker_.active();
        const double want = playing ? 1.0 : 0.0;
        if (gate_ < want) gate_ = gate_ + fade_step_ > want ? want : gate_ + fade_step_;
        else if (gate_ > want) gate_ = gate_ - fade_step_ < want ? want : gate_ - fade_step_;
        return s * gate_;
    }

    double tracked_sample(double b) noexcept {
        tracker_.process(b);
        if (tracker_.lock_event()) {
            osc_.lock_to(tracker_.crossing_age(), tracker_.sub_period());
            update_compensation();
        }
        const double target = tracker_.locked() ? tracker_.amplitude() * comp_ : 0.0;
        amp_ += env_a_ * (target - amp_);
        return osc_.tick() * amp_ * amount_gain_;
    }

    double kick_sample(double b) noexcept {
        const double s = kick_.tick(b) * amount_gain_;
        // The sine starts from zero phase, so the gate can open at once: a
        // 20 ms fade-in would take the attack off a 40 ms tail.
        if (kick_.triggered()) gate_ = 1.0;
        return s;
    }

    void set_kick() noexcept { kick_.set(smoother(kKickFreq).current(), smoother(kKickDecay).current() * 1e-3); }

    // The band-pass is not unity at the tracked frequency (-0.5 dB at 82 Hz
    // in Normal), so Amount would read low; divide by its response there.
    void update_compensation() noexcept {
        const double f = tracker_.band_hz();
        double mag = 1.0;
        for (int i = 0; i < 2; ++i) {
            mag *= std::abs(dsp::response(hp_c_[i], f, sample_rate()));
            mag *= std::abs(dsp::response(lp_c_[i], f, sample_rate()));
        }
        comp_ = mag > 1.0 / kMaxComp ? 1.0 / mag : kMaxComp;
    }

    void design_band() noexcept {
        kick_mode_ = value(kMode) >= 0.5f;
        const int r = static_cast<int>(value(kRange) + 0.5f);
        const Band& band = kick_mode_ ? kKickBand : kBands[r < 0 ? 0 : r > 2 ? 2 : r];
        design_pair(true, band.lo, sample_rate(), hp_c_);
        design_pair(false, band.hi, sample_rate(), lp_c_);
        tracker_.prepare(sample_rate(), band.lo, band.hi);
        comp_ = 1.0;
    }

    void design_lowpass() noexcept {
        design_pair(false, smoother(kLowpass).current(), sample_rate(), sub_lp_c_);
    }

    void clear_state() noexcept {
        for (auto& s : hp_) s.reset();
        for (auto& s : lp_) s.reset();
        for (auto& s : sub_lp_) s.reset();
        tracker_.reset();
        osc_.reset();
        kick_.reset();
        amp_ = gate_ = 0.0;
        comp_ = 1.0;
        sub_peak_ = 0.0;
    }

    dsp::BiquadCoeffs hp_c_[2], lp_c_[2], sub_lp_c_[2];
    dsp::BiquadState hp_[2], lp_[2], sub_lp_[2];
    SubTracker tracker_;
    SubOsc osc_;
    KickSub kick_;
    bool kick_mode_ = false;
    double env_a_ = 0.0, fade_step_ = 0.0;
    double amp_ = 0.0, gate_ = 0.0, comp_ = 1.0;
    double amount_gain_ = 1.0, mix_gain_ = 1.0;
    double sub_peak_ = 0.0;
};

}  // namespace

std::unique_ptr<Processor> make_sub() { return std::make_unique<Sub>(); }

}  // namespace sonora::native
