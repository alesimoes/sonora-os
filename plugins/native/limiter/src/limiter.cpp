// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/limiter.h"

#include <cmath>
#include <vector>

#include "sonora/dsp/limiter.h"
#include "sonora/dsp/limiter_instant.h"
#include "sonora/dsp/math.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace limiter;

const char* const kOffOn[] = {"off", "on"};
const char* const kLinks[] = {"unlinked", "linked"};

// The guard's own look-ahead: long enough that its ramps put little energy
// near Nyquist (2 ms measured no better on full-band noise), short enough
// to keep the chain's latency down.
constexpr double kGuardLookaheadSeconds = 0.001;
// Below this the limiter runs with no look-ahead at all (the default): the
// instant limiter, no latency, sample-peak ceiling. A look-ahead shorter than
// the detector's own guard (a few samples) is not a design, so the range
// between 0 and here is "off" rather than a limiter that cannot prepare.
constexpr float kMinLookaheadMs = 0.5f;
// The instant limiter's hold: a little over half a cycle of 42 Hz, so the
// release never works inside the cycle of a bass note (limiter_instant.h).
constexpr double kInstantHoldSeconds = 0.012;

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"input", "Input", Unit::Decibel, Taper::Linear, 0.0f, 24.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"ceiling", "Ceiling", Unit::Decibel, Taper::Linear, -12.0f, 0.0f, -1.0f, 20.0f, true, false, false, "%.1f dBTP", nullptr, 0},
    {"release", "Release", Unit::Milliseconds, Taper::Log, 1.0f, 1000.0f, 50.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"lookahead", "Look-ahead", Unit::Milliseconds, Taper::Linear, 0.0f, 5.0f, 0.0f, 0.0f, false, true, false, "%.1f ms", nullptr, 0},
    // Switching detection changes the need, not the audio path: the gain
    // ramps to the new need through the same averaging, so no declick.
    {"true_peak", "True peak", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, false, "%.0f", kOffOn, 2},
    {"link", "Stereo link", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, true, false, false, "%.0f", kLinks, 2},
};

const Descriptor kDesc = {"org.sonora.limiter", "AS Limiter", "Dynamics", 1, kParams, kParamCount, 1, 2, false};

// What an editor draws (ui_hints.h). The gain reduction is the deepest the
// look-ahead stage or the true-peak guard took since the last frame.
constexpr std::uint32_t kMeterGr = 0, kMeterIn = 1, kMeterOut = 2;
const MeterDecl kMeters[] = {kGainReductionMeter, kInputMeter, kOutputMeter};
// Written by the host's control thread from the ResponseModel, not process().
const CurveDecl kCurves[] = {{"transfer", "Transfer curve", "dB", "dB", 128, false, -60.0f, 0.0f, -60.0f, 12.0f}};
const ParamHint kHints[] = {
    {"input", "Level", Widget::Knob, "transfer"},
    {"ceiling", "Level", Widget::Knob, "transfer"},
    {"release", "Timing", Widget::Knob, nullptr},
    {"lookahead", "Timing", Widget::Knob, nullptr},
    {"true_peak", "Detection", Widget::Switch, nullptr},
    {"link", "Detection", Widget::Choice, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 3, kCurves, 1};

class Limiter final : public ProcessorBase {
public:
    Limiter() : ProcessorBase(kDesc) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }
    const ResponseModel* response() const noexcept override { return limiter_response(); }

protected:
    void on_publish(Telemetry& t) noexcept override {
        // Both report the deepest reduction as a value <= 0.
        const double deepest = instant_ ? inst_.take_gain_reduction_db()
                                        : std::fmin(lim_.take_gain_reduction_db(), guard_.take_gain_reduction_db());
        t.meter(kMeterGr, static_cast<float>(deepest < 0.0 ? -deepest : 0.0));
    }

    bool on_prepare() override {
        instant_ = value(kLookahead) < kMinLookaheadMs;
        ceiling_.assign(max_frames(), 1.0);
        if (instant_) {
            inst_.prepare(sample_rate(), channels());
            inst_.set_hold(kInstantHoldSeconds);
            inst_.set_true_peak(value(kTruePeak) >= 0.5f);
            inst_.set_linked(value(kLink) >= 0.5f);
            set_latency(dsp::InstantLimiter::latency());
            return true;
        }
        const auto la = static_cast<std::uint32_t>(std::lround(value(kLookahead) * 1e-3 * sample_rate()));
        const auto gla = static_cast<std::uint32_t>(std::lround(kGuardLookaheadSeconds * sample_rate()));
        if (!lim_.prepare(sample_rate(), channels(), la)) return false;
        if (!guard_.prepare(sample_rate(), channels(), max_frames(), gla)) return false;
        ceiling_.assign(max_frames(), 1.0);
        set_latency(lim_.latency() + guard_.latency());
        return true;
    }

    void on_reset() noexcept override {
        inst_.reset();
        lim_.reset();
        guard_.reset();
    }

    void on_param(std::uint32_t index, bool) noexcept override {
        if (index == kTruePeak) {
            lim_.set_true_peak(value(kTruePeak) >= 0.5f);
            guard_.set_true_peak(value(kTruePeak) >= 0.5f);
            inst_.set_true_peak(value(kTruePeak) >= 0.5f);
        }
        if (index == kLink) {
            lim_.set_linked(value(kLink) >= 0.5f);
            guard_.set_linked(value(kLink) >= 0.5f);
            inst_.set_linked(value(kLink) >= 0.5f);
        }
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        float frame[dsp::LookaheadLimiter::kMaxChannels];
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double drive = dsp::db_to_gain(smoother(kInput).next());
            ceiling_[i] = dsp::db_to_gain(smoother(kCeiling).next());
            lim_.set_ceiling(ceiling_[i]);
            inst_.set_ceiling(ceiling_[i]);
            // The release coefficient is an exp(); recomputed only while
            // the release is being moved.
            if (smoother(kRelease).moving() || i == 0) {
                const double r = smoother(kRelease).next() * 1e-3;
                lim_.set_release(r);
                guard_.set_release(r);
                inst_.set_release(r);
            } else {
                smoother(kRelease).next();
            }
            for (std::uint32_t c = 0; c < chs; ++c) frame[c] = static_cast<float>(in[c][i] * drive);
            if (instant_) {
                inst_.process_frame(frame);
            } else {
                lim_.process_frame(frame);
            }
            for (std::uint32_t c = 0; c < chs; ++c) out[c][i] = frame[c];
        }
        if (instant_) return;
        // The ceiling guarantee, on what the look-ahead stage made.
        guard_.process(out, ceiling_.data(), frames);
    }

private:
    dsp::LookaheadLimiter lim_;
    dsp::TruePeakGuard guard_;
    dsp::InstantLimiter inst_;
    bool instant_ = true;
    std::vector<double> ceiling_;  // per sample of the block, sized in prepare
};

}  // namespace

std::unique_ptr<Processor> make_limiter() { return std::make_unique<Limiter>(); }

}  // namespace sonora::native
