// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/micro_pitch.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/delay_line.h"
#include "sonora/dsp/math.h"
#include "sonora/native/mix_law.h"
#include "sonora/native/processor_base.h"
#include "splice_voice.h"

namespace sonora::native {

namespace {

using namespace micro_pitch;

const char* const kModes[] = {"detune", "doubler"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"mode", "Mode", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kModes, 2},
    {"detune_a", "Detune up", Unit::Cents, Taper::Linear, 0.0f, 50.0f, 9.0f, 30.0f, true, false, false, "%.1f ct", nullptr, 0},
    {"detune_b", "Detune down", Unit::Cents, Taper::Linear, 0.0f, 50.0f, 9.0f, 30.0f, true, false, false, "%.1f ct", nullptr, 0},
    {"delay_a", "Delay up", Unit::Milliseconds, Taper::Linear, 10.0f, 60.0f, 15.0f, 100.0f, true, false, false, "%.1f ms", nullptr, 0},
    {"delay_b", "Delay down", Unit::Milliseconds, Taper::Linear, 10.0f, 60.0f, 22.0f, 100.0f, true, false, false, "%.1f ms", nullptr, 0},
    {"width", "Width", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"mono_safety", "Mono safety", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"low_cut_on", "Voice low cut in", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, false, true, "%.0f", nullptr, 0},
    {"low_cut", "Voice low cut", Unit::Hertz, Taper::Log, 40.0f, 1000.0f, 300.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 35.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
};

const Descriptor kDesc = {"org.sonora.micro_pitch", "AS Micro Pitch", "Modulation", 1, kParams, kParamCount, 1, 2, false};

const MeterDecl kMeters[] = {kInputMeter, kOutputMeter};
const ParamHint kHints[] = {
    {"mode", "Voices", Widget::Choice, nullptr},
    {"detune_a", "Voices", Widget::Knob, nullptr},
    {"detune_b", "Voices", Widget::Knob, nullptr},
    {"delay_a", "Voices", Widget::Knob, nullptr},
    {"delay_b", "Voices", Widget::Knob, nullptr},
    {"width", "Stereo", Widget::Knob, nullptr},
    {"mono_safety", "Stereo", Widget::Knob, nullptr},
    {"low_cut_on", "Voice tone", Widget::Switch, nullptr},
    {"low_cut", "Voice tone", Widget::Knob, nullptr},
    {"mix", "Output", Widget::Knob, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 2, nullptr, 0};

constexpr double kLineMs = 150.0;  // longest delay, window, jump and search, with room
constexpr std::uint32_t kControl = 16;  // samples between two designs of the low cut
// Doubler drift: two incommensurate sines a voice, 0.7 and 0.3 of the depth.
constexpr double kDriftHz[2][2] = {{0.43, 1.13}, {0.57, 0.97}};
constexpr double kDriftStart[2][2] = {{0.0, 0.25}, {0.5, 0.75}};  // cycles

class MicroPitch final : public ProcessorBase {
public:
    MicroPitch() : ProcessorBase(kDesc) { publish_levels(0, 1); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }

protected:
    bool on_prepare() override {
        line_.prepare(static_cast<std::uint32_t>(std::ceil(kLineMs * 1e-3 * sample_rate())));
        for (auto& v : voice_) v.prepare(sample_rate());
        update_low_cut(0, true);
        return true;
    }

    void on_reset() noexcept override {
        line_.reset();
        for (auto& v : voice_) v.reset();
        for (int v = 0; v < 2; ++v) {
            for (int k = 0; k < 2; ++k) phase_[v][k] = kDriftStart[v][k];
        }
        hp_.reset();
        ctl_left_ = 0;
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (index == kLowCut && jump) update_low_cut(0, true);
        // Both switch at the bottom of a declick: what did not run meanwhile
        // starts from rest.
        if (index == kLowCutOn) hp_.reset();
        if (index == kMode) {
            for (auto& v : voice_) v.reset();
        }
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const bool stereo = channels() == 2;
        const bool doubler = value(kMode) >= 0.5f;
        const bool cut = value(kLowCutOn) >= 0.5f;
        const double ms = sample_rate() * 1e-3;
        const double half_window = 0.5 * kWindowMs * ms;
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double cents[2] = {smoother(kDetuneA).next(), -smoother(kDetuneB).next()};
            const double delay[2] = {smoother(kDelayA).next() * ms, smoother(kDelayB).next() * ms};
            const double width = smoother(kWidth).next() * 0.01;
            const double safe = smoother(kMonoSafety).next() * 0.01;
            const double mix = smoother(kMix).next() * 0.01;
            if (ctl_left_ == 0) {
                update_low_cut(kControl, false);
                ctl_left_ = kControl;
            }
            --ctl_left_;
            const dsp::SvfState::Derived& dh = hp_ramp_.next();
            if (cents[0] != cents_[0] || cents[1] != cents_[1]) set_ratios(cents);
            if (width != width_) set_pan(width);

            const double l = in[0][i];
            const double r = stereo ? in[1][i] : l;
            const double mono = 0.5 * (l + r);
            line_.push(static_cast<float>(cut ? hp_.tick(dh, mono) : mono));

            double wet[2];
            for (int v = 0; v < 2; ++v) {
                if (doubler) {
                    // The drift whose fastest slope is the set detune.
                    const double slope = dsp::kTwoPi * (0.7 * kDriftHz[v][0] + 0.3 * kDriftHz[v][1]);
                    const double depth = std::fabs(ratio_[v] - 1.0) / slope * sample_rate();
                    const double w = 0.7 * std::sin(dsp::kTwoPi * phase_[v][0]) +
                                     0.3 * std::sin(dsp::kTwoPi * phase_[v][1]);
                    wet[v] = line_.read_lagrange3(std::max(2.0, delay[v] + depth * w));
                } else {
                    // x averages half the window, so the knob is the average delay.
                    wet[v] = voice_[v].process(line_, std::max(0.0, delay[v] - half_window), ratio_[v]);
                }
                for (int k = 0; k < 2; ++k) {
                    phase_[v][k] += kDriftHz[v][k] / sample_rate();
                    if (phase_[v][k] >= 1.0) phase_[v][k] -= 1.0;
                }
            }

            const double dry = dry_at_unity(mix);
            if (!stereo) {
                out[0][i] = static_cast<float>(dry * l + mix * 0.5 * (wet[0] + wet[1]));
                continue;
            }
            // Constant-power pan, the up copy left and the down copy right.
            const double wl = near_ * wet[0] + far_ * wet[1];
            const double wr = far_ * wet[0] + near_ * wet[1];
            // Mono safety takes the copies' middle away and keeps their
            // difference, raised so the two sides keep their level
            // (3 dB at 100 %). L + R then holds (1 - safe) of the copies.
            const double mid = (1.0 - safe) * 0.5 * (wl + wr);
            const double side = (1.0 + safe * (1.4142135623730951 - 1.0)) * 0.5 * (wl - wr);
            out[0][i] = static_cast<float>(dry * l + mix * (mid + side));
            out[1][i] = static_cast<float>(dry * r + mix * (mid - side));
        }
    }

private:
    void set_ratios(const double* cents) noexcept {
        for (int v = 0; v < 2; ++v) {
            cents_[v] = cents[v];
            ratio_[v] = std::exp2(cents[v] / 1200.0);
        }
    }

    void set_pan(double width) noexcept {
        width_ = width;
        const double a = (1.0 - width) * dsp::kTwoPi / 8.0;
        near_ = std::cos(a);
        far_ = std::sin(a);
    }

    void update_low_cut(std::uint32_t m, bool jump) noexcept {
        if (!jump && !smoother(kLowCut).moving()) return;
        const double f = jump ? smoother(kLowCut).current() : smoother(kLowCut).advance(m);
        const auto c = dsp::to_svf(dsp::design_matched({dsp::Shape::HighPass, f, 0.7071067811865476, 0.0}, sample_rate()));
        if (jump) hp_ramp_.set(c);
        else hp_ramp_.ramp_to(c, m);
    }

    dsp::DelayLine line_;
    SpliceVoice voice_[2];
    double phase_[2][2] = {};
    double cents_[2] = {1e9, 1e9}, ratio_[2] = {1.0, 1.0};
    double width_ = -1.0, near_ = 1.0, far_ = 0.0;
    dsp::SvfRamp hp_ramp_;
    dsp::SvfState hp_;
    std::uint32_t ctl_left_ = 0;
};

}  // namespace

std::unique_ptr<Processor> make_micro_pitch() { return std::make_unique<MicroPitch>(); }

}  // namespace sonora::native
