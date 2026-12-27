// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/tuner.h"

#include <algorithm>
#include <cmath>

#include "sonora/native/processor_base.h"
#include "sonora/native/tuner_follow.h"
#include "sonora/native/tuner_pitch.h"
#include "sonora/native/ui_hints.h"

namespace sonora::native {

namespace {

using namespace tuner;

const char* const kKeys[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
const char* const kScales[] = {"chromatic", "major", "minor", "harmonic minor", "major pentatonic", "minor pentatonic"};
const char* const kRanges[] = {"low (65-500 Hz)", "medium (100-800 Hz)", "high (160-1100 Hz)"};

// Key and scale are stepped and reach the audio only through the eased
// correction, which is why they need neither a ramp nor a declick.
const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"key", "Key", Unit::Choice, Taper::Stepped, 0.0f, 11.0f, 0.0f, 0.0f, true, false, false, "%.0f", kKeys, 12},
    {"scale", "Scale", Unit::Choice, Taper::Stepped, 0.0f, 5.0f, 0.0f, 0.0f, true, false, false, "%.0f", kScales, 6},
    {"speed", "Retune speed", Unit::Milliseconds, Taper::Linear, 0.0f, 400.0f, 50.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"amount", "Amount", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"range", "Voice range", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 1.0f, 0.0f, false, true, false, "%.0f", kRanges, 3},
    {"reference", "Reference A4", Unit::Hertz, Taper::Linear, 415.0f, 466.0f, 440.0f, 50.0f, true, false, false, "%.1f Hz", nullptr, 0},
};

const Descriptor kDesc = {"org.sonora.tuner", "AS Tuner", "Pitch", 1, kParams, kParamCount, 1, 2, false};

const ParamHint kHints[] = {
    {"key", "Notes", Widget::Choice, nullptr},      {"scale", "Notes", Widget::Choice, nullptr},
    {"speed", "Correction", Widget::Knob, nullptr}, {"amount", "Correction", Widget::Knob, nullptr},
    {"range", "Voice", Widget::Choice, nullptr},    {"reference", "Voice", Widget::Knob, nullptr},
};
enum : std::uint32_t { kInSlot, kOutSlot, kHeardSlot, kTargetSlot, kCorrectionSlot };
const MeterDecl kMeters[] = {
    kInputMeter,
    kOutputMeter,
    {"heard", "Pitch heard", "MIDI", MeterKind::Other, 0.0f, 127.0f},
    {"target", "Target note", "MIDI", MeterKind::Other, 0.0f, 127.0f},
    {"correction", "Correction", "cents", MeterKind::Other, -600.0f, 600.0f},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, sizeof kMeters / sizeof kMeters[0], nullptr, 0};

class Tuner final : public ProcessorBase {
public:
    Tuner() : ProcessorBase(kDesc) { publish_levels(kInSlot, kOutSlot); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }

protected:
    void on_publish(Telemetry& t) noexcept override {
        const bool voice = follow_.tracking() && heard_ >= 0.0 && notes_.note() >= 0;
        t.meter(kHeardSlot, voice ? static_cast<float>(heard_) : kNoNote);
        t.meter(kTargetSlot, voice ? static_cast<float>(notes_.note()) : kNoNote);
        t.meter(kCorrectionSlot, static_cast<float>(cents_));
    }

    bool on_prepare() override {
        long r = std::lround(value(kRange));
        r = r < 0 ? 0 : (r > 2 ? 2 : r);
        if (!yin_.prepare(sample_rate(), kRangeMinHz[r], kRangeMaxHz[r])) return false;
        if (!shifter_.prepare(sample_rate(), kRangeMinHz[r], channels())) return false;
        set_latency(shifter_.latency());
        hop_s_ = yin_.hop_seconds();
        hop_len_ = std::max(1L, std::lround(hop_s_ * sample_rate()));
        follow_.prepare(hop_s_);
        notes_.prepare(hop_s_);
        on_reset();
        return true;
    }

    void on_reset() noexcept override {
        yin_.reset();
        shifter_.reset();
        follow_.reset();
        notes_.reset();
        cents_ = 0.0;
        heard_ = -1.0;
        ratio_ = ratio_to_ = 1.0;
        snap_ = false;
        period_ = period_to_ = std::max(shifter_.min_period(), std::min(shifter_.max_period(), sample_rate() / 200.0));
        period_inc_ = ratio_inc_ = 0.0;
        ramp_left_ = 0;
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const float inv_chs = 1.0f / static_cast<float>(chs);
        for (std::uint32_t k = 0; k < frames; ++k) {
            const double amount = smoother(kAmount).next();
            const double speed = smoother(kSpeed).next();
            const double ref = smoother(kReference).next();
            float x[2] = {0.0f, 0.0f}, y[2] = {0.0f, 0.0f};
            float mono = 0.0f;
            for (std::uint32_t c = 0; c < chs; ++c) {
                x[c] = in[c][k];
                mono += x[c];
            }
            if (yin_.push(mono * inv_chs)) hop(amount, speed, ref);
            advance();
            shifter_.tick(x, y, period_, ratio_, snap_);
            for (std::uint32_t c = 0; c < chs; ++c) out[c][k] = y[c];
        }
    }

private:
    // One detector result: the period the shifter's grains follow, and the
    // correction toward the chosen note. Which period is believed and which
    // note is held are tuner_follow.h's.
    void hop(double amount, double speed_ms, double ref_hz) noexcept SONORA_RT {
        const YinDetector::Result& r = yin_.result();
        const bool was_tracking = follow_.tracking();
        const double beside = follow_.wants_near(r.voiced, r.period)
                                  ? yin_.dip_near(follow_.running(), kGuardRatio, kStayAperiodicity)
                                  : 0.0;
        double period_to = period_to_;
        if (follow_.push(r.voiced, r.period, beside)) {
            period_to = std::max(shifter_.min_period(), std::min(shifter_.max_period(), follow_.period()));
            correct(period_to, amount, speed_ms, ref_hz);
        } else if (!follow_.tracking()) {
            release();
        }
        cents_ = std::max(-kMaxCents, std::min(kMaxCents, cents_));
        // Aligned while there is a voice, and after it for as long as any
        // correction is left: the release is heard as the pitch easing back,
        // on the voice's own period grid, and only then does the shifter
        // land (PsolaShifter::grain). Letting go the moment the hold ran out
        // cut the correction in one grain, with a phase jump of up to a
        // period.
        snap_ = follow_.tracking() || cents_ != 0.0;
        ramp_to(period_to, std::exp2(cents_ / 1200.0), was_tracking && !follow_.jumped());
    }

    void correct(double period, double amount, double speed_ms, double ref_hz) noexcept SONORA_RT {
        const double midi = 69.0 + 12.0 * std::log2(sample_rate() / (period * ref_hz));
        heard_ = midi;
        const int tonic = static_cast<int>(std::lround(value(kKey)));
        const long sc = std::lround(value(kScale));
        const unsigned mask = kScaleMasks[sc < 0 ? 0 : (sc >= static_cast<long>(kScaleCount) ? kScaleCount - 1 : sc)];
        const int note = notes_.push(midi, tonic, mask);
        // A leap not yet confirmed: the note is still the old one, and
        // pulling the new pitch to it was a correction of the whole leap for
        // a hop (-280 cents at an A3 to C4 step at speed 0, a 2 dB dip in the
        // voice's envelope). The correction stays where it was until the
        // leap is followed or turns out to be vibrato.
        if (notes_.leaping()) return;
        const double target = (static_cast<double>(note) - midi) * amount;  // semitones x 100 x (amount / 100)
        const double alpha = speed_ms < 1.0 ? 1.0 : 1.0 - std::exp(-hop_s_ / (speed_ms * 1e-3));
        cents_ += alpha * (target - cents_);
    }

    // The voice is gone: the correction eases back to nothing and the next
    // note starts from the nearest, not the last.
    void release() noexcept SONORA_RT {
        cents_ -= cents_ * (1.0 - std::exp(-hop_s_ / kReleaseSeconds));
        if (std::fabs(cents_) < kReleasedCents) cents_ = 0.0;
        notes_.reset();
    }

    // The period and the ratio reach the shifter as a line across the hop,
    // not a step every 8 ms: at Speed 0 the detector's frame-to-frame jitter
    // went straight into the pitch as steps. A period that is not a
    // continuation of the last (the first of a voice, a new note) is taken
    // at once: a line from one note's period to another's would sweep the
    // grain grid through periods the voice never had.
    void ramp_to(double period, double ratio, bool glide_period) noexcept SONORA_RT {
        period_to_ = period;
        ratio_to_ = ratio;
        if (!glide_period) period_ = period;
        const double k = 1.0 / static_cast<double>(hop_len_);
        period_inc_ = (period_to_ - period_) * k;
        ratio_inc_ = (ratio_to_ - ratio_) * k;
        ramp_left_ = hop_len_;
    }

    // One sample of the line; it lands exactly on its end the sample before
    // the next hop, so nothing accumulates.
    void advance() noexcept SONORA_RT {
        if (ramp_left_ == 0) return;
        if (--ramp_left_ == 0) {
            period_ = period_to_;
            ratio_ = ratio_to_;
            return;
        }
        period_ += period_inc_;
        ratio_ += ratio_inc_;
    }

    YinDetector yin_;
    PsolaShifter shifter_;
    PitchFollower follow_;
    NoteHold notes_;
    double hop_s_ = 0.005;
    long hop_len_ = 1, ramp_left_ = 0;
    double heard_ = -1.0;  // the last believed pitch, fractional MIDI
    double cents_ = 0.0, ratio_ = 1.0, ratio_to_ = 1.0, ratio_inc_ = 0.0;
    double period_ = 240.0, period_to_ = 240.0, period_inc_ = 0.0;
    bool snap_ = false;
};

}  // namespace

std::unique_ptr<Processor> make_tuner() { return std::make_unique<Tuner>(); }

}  // namespace sonora::native
