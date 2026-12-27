// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/mastering2/stage.h"

#include <cmath>
#include <utility>

#include "sonora/dsp/loudness.h"
#include "sonora/dsp/math.h"
#include "sonora/native/processor_base.h"

namespace sonora::native::mastering2 {

namespace {
constexpr double kFadeSeconds = 0.010;
// Beyond the latency: the time a restarted processor's filters and detectors
// get before they are heard.
constexpr double kWarmSeconds = 0.050;
constexpr double kMeterSeconds = 0.300;
// The short-term loudness window's length, so the match follows a passage and
// not a beat.
constexpr double kMatchSeconds = 3.0;
constexpr double kMatchRangeDb = 12.0;
constexpr double kSilence = 1e-7;  // -70 dB: nothing to steer by

float power_db(double p) noexcept { return static_cast<float>(p > 1e-12 ? 10.0 * std::log10(p) : -120.0); }

std::uint32_t samples(double seconds, double rate) {
    const long n = std::lround(seconds * rate);
    return n < 1 ? 1u : static_cast<std::uint32_t>(n);
}
}  // namespace

Stage::Stage(std::unique_ptr<Processor> processor) : processor_(std::move(processor)) {
    if (!processor_) return;
    // Inside the console it is not the insert, so the host must not bind it.
    if (auto* base = dynamic_cast<ProcessorBase*>(processor_.get())) {
        base->telemetry().withhold();
        const UiHints* ui = processor_->ui_hints();
        if (ui != nullptr && ui->meter_count > 0 && ui->meters[0].kind == MeterKind::GainReduction) {
            metered_ = processor_.get();
        }
    }
}

bool Stage::prepare(double sample_rate, std::uint32_t max_frames, std::uint32_t channels) {
    if (channels == 0 || channels > kMaxChannels) return false;
    rate_ = sample_rate;
    channels_ = channels;
    latency_ = 0;
    if (processor_) {
        if (!processor_->prepare(sample_rate, max_frames, channels)) return false;
        latency_ = processor_->latency();
        const std::uint32_t n = processor_->descriptor().param_count;
        pending_.assign(n, 0.0f);
        has_pending_.assign(n, 0);
        events_.assign(n, ParamEvent{0, 0, 0.0f});
    }
    for (std::uint32_t c = 0; c < channels; ++c) {
        line_[c].assign(latency_ + 1, 0.0f);
        in_[c].assign(max_frames, 0.0f);
        dry_[c].assign(max_frames, 0.0f);
        wet_[c].assign(max_frames, 0.0f);
    }
    fade_len_ = samples(kFadeSeconds, sample_rate);
    warm_len_ = latency_ + samples(kWarmSeconds, sample_rate);
    dsp::k_weighting(sample_rate, k1_, k2_);
    reset();
    return true;
}

void Stage::reset() noexcept {
    if (processor_) processor_->reset();
    for (auto& line : line_) {
        for (float& v : line) v = 0.0f;
    }
    line_pos_ = 0;
    // From reset the processor and the delay line start together, as a
    // freshly prepared chain does: no warm-up.
    running_ = on_ && processor_ != nullptr;
    warm_ = 0;
    fade_ = running_ ? fade_len_ : 0;
    dry_w_ = Weighting{};
    wet_w_ = Weighting{};
    match_gain_ = 1.0;
    in_power_ = out_power_ = 0.0;
}

void Stage::set_on(bool on, bool jump) noexcept {
    if (on == on_) return;
    on_ = on;
    if (!processor_) return;
    if (jump) {
        if (on && !running_) processor_->reset();
        running_ = on;
        warm_ = 0;
        fade_ = on ? fade_len_ : 0;
        return;
    }
    if (on && !running_) {
        processor_->reset();
        dry_w_ = Weighting{};
        wet_w_ = Weighting{};
        match_gain_ = 1.0;
        running_ = true;
        warm_ = warm_len_;
        fade_ = 0;
    }
}

void Stage::set(std::uint32_t index, float value, bool jump) noexcept {
    if (!processor_) return;
    if (jump || !running_) {
        processor_->set_param(index, value);
        if (index < has_pending_.size()) has_pending_[index] = 0;
        return;
    }
    if (index >= pending_.size()) return;
    pending_[index] = value;
    has_pending_[index] = 1;
}

double Stage::weighted_power(Weighting& w, const std::vector<float>* x, std::uint32_t frames) noexcept {
    double sum = 0.0;
    for (std::uint32_t c = 0; c < channels_; ++c) {
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double y = w.b[c].tick(k2_, w.a[c].tick(k1_, x[c][i]));
            sum += y * y;
        }
    }
    return sum / frames;
}

void Stage::match_level(std::uint32_t frames) noexcept {
    const double keep = std::exp(-static_cast<double>(frames) / (kMatchSeconds * rate_));
    dry_w_.power += (1.0 - keep) * (weighted_power(dry_w_, dry_, frames) - dry_w_.power);
    wet_w_.power += (1.0 - keep) * (weighted_power(wet_w_, wet_, frames) - wet_w_.power);
    double target = match_ ? match_gain_ : 1.0;
    // The trackers start from rest together, so their ratio means something
    // long before 3 s are full; the gate asks for the level it would read.
    if (match_ && dry_w_.power > kSilence && wet_w_.power > kSilence) {
        const double limit = dsp::db_to_gain(kMatchRangeDb);
        target = dsp::clamp(std::sqrt(dry_w_.power / wet_w_.power), 1.0 / limit, limit);
    }
    // 100 ms on the gain itself: switching the match is a change of level and
    // must not step.
    target = match_gain_ + (target - match_gain_) * (1.0 - std::exp(-static_cast<double>(frames) / (0.1 * rate_)));
    if (!match_ && std::fabs(target - 1.0) < 1e-7) target = 1.0;
    if (target == 1.0 && match_gain_ == 1.0) return;
    const double step = (target - match_gain_) / frames;
    for (std::uint32_t c = 0; c < channels_; ++c) {
        double g = match_gain_;
        for (std::uint32_t i = 0; i < frames; ++i) {
            g += step;
            wet_[c][i] = static_cast<float>(wet_[c][i] * g);
        }
    }
    match_gain_ = target;
}

void Stage::mix(float* const* io, std::uint32_t frames) noexcept {
    for (std::uint32_t i = 0; i < frames; ++i) {
        if (warm_ > 0) {
            --warm_;
        } else if (on_) {
            if (fade_ < fade_len_) ++fade_;
        } else if (fade_ > 0) {
            --fade_;
        }
        if (fade_ == fade_len_) {
            for (std::uint32_t c = 0; c < channels_; ++c) io[c][i] = wet_[c][i];
        } else if (fade_ == 0) {
            for (std::uint32_t c = 0; c < channels_; ++c) io[c][i] = dry_[c][i];
        } else {
            const double m = static_cast<double>(fade_) / fade_len_;
            for (std::uint32_t c = 0; c < channels_; ++c) {
                io[c][i] = static_cast<float>(dry_[c][i] + m * (static_cast<double>(wet_[c][i]) - dry_[c][i]));
            }
        }
    }
    if (!on_ && fade_ == 0) running_ = false;
}

void Stage::track(double& tracker, double power, std::uint32_t frames) noexcept {
    tracker += (power - tracker) * (1.0 - std::exp(-static_cast<double>(frames) / (kMeterSeconds * rate_)));
}

void Stage::process(float* const* io, std::uint32_t frames, const Transport& transport) noexcept {
    if (frames == 0) return;
    double in_sum = 0.0;
    for (std::uint32_t c = 0; c < channels_; ++c) {
        for (std::uint32_t i = 0; i < frames; ++i) in_sum += static_cast<double>(io[c][i]) * io[c][i];
    }
    track(in_power_, in_sum / (frames * channels_), frames);
    if (!processor_) {
        out_power_ = in_power_;
        return;
    }
    const std::uint32_t len = latency_ + 1;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const std::uint32_t read = line_pos_ + 1 == len ? 0 : line_pos_ + 1;  // latency_ samples ago
        for (std::uint32_t c = 0; c < channels_; ++c) {
            in_[c][i] = io[c][i];
            line_[c][line_pos_] = io[c][i];
            dry_[c][i] = line_[c][read];
        }
        line_pos_ = read;
    }
    if (running_) {
        std::uint32_t n = 0;
        for (std::uint32_t p = 0; p < has_pending_.size(); ++p) {
            if (!has_pending_[p]) continue;
            has_pending_[p] = 0;
            events_[n++] = ParamEvent{0, p, pending_[p]};
        }
        const float* in[kMaxChannels] = {in_[0].data(), channels_ > 1 ? in_[1].data() : nullptr};
        float* out[kMaxChannels] = {wet_[0].data(), channels_ > 1 ? wet_[1].data() : nullptr};
        const AudioBuffers b{in, out, nullptr, channels_, 0, frames};
        processor_->process(b, events_.data(), n, transport);
        if (match_ || match_gain_ != 1.0) match_level(frames);
        mix(io, frames);
    } else {
        for (std::uint32_t c = 0; c < channels_; ++c) {
            for (std::uint32_t i = 0; i < frames; ++i) io[c][i] = dry_[c][i];
        }
    }
    double out_sum = 0.0;
    for (std::uint32_t c = 0; c < channels_; ++c) {
        for (std::uint32_t i = 0; i < frames; ++i) out_sum += static_cast<double>(io[c][i]) * io[c][i];
    }
    track(out_power_, out_sum / (frames * channels_), frames);
}

StageMeter Stage::meter() const noexcept {
    StageMeter m;
    m.in_db = power_db(in_power_);
    m.out_db = power_db(out_power_);
    m.change_db = in_power_ > kSilence && out_power_ > kSilence ? m.out_db - m.in_db : 0.0f;
    return m;
}

float Stage::gain_reduction_db() const noexcept {
    if (metered_ == nullptr || !running_) return 0.0f;
    return static_cast<const ProcessorBase*>(metered_)->telemetry().block().meters[0].load(std::memory_order_relaxed);
}

}  // namespace sonora::native::mastering2
