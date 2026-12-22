// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/loudness.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "sonora/native/clip.h"

namespace sonora::finisher::modern {

namespace {

// The clip kernel's own ranges (clip.h): the macro never asks past them.
constexpr double kClipInputMaxDb = 18.0;
constexpr double kClipCeilingMinDb = -12.0;
constexpr std::uint32_t kClipQualityOff = 3;  // no oversampler, latency 0

double db_to_gain(double db) noexcept { return std::pow(10.0, db / 20.0); }

float sane_percent(float loud) noexcept {
    return std::isfinite(loud) ? std::clamp(loud, 0.0f, kLoudMaxPercent) : 0.0f;
}

}  // namespace

LoudSettings loud_settings(const LoudCurve& curve, float loud_percent) noexcept {
    const double l = static_cast<double>(sane_percent(loud_percent)) * 0.01;
    LoudSettings s;
    s.input_db = std::clamp(curve.input_db * l, 0.0, kClipInputMaxDb);
    s.ceiling_db = std::clamp(curve.ceiling_db * l, kClipCeilingMinDb, 0.0);
    s.makeup_db = curve.makeup_db * l;
    return s;
}

bool LoudnessStage::prepare(const LoudCurve& curve, PathFactory& factory, double sample_rate,
                            std::uint32_t max_frames, std::uint32_t channels, std::string& error) {
    clip_.reset();
    curve_ = curve;
    if (!curve.present || curve.gated) return true;
    channels_ = std::min<std::uint32_t>(channels, 2);
    max_frames_ = max_frames;
    if (channels_ == 0 || max_frames_ == 0) {
        error = "loudness: no channels or no frames";
        return false;
    }
    auto p = factory.create(kLoudnessKernel);
    if (p == nullptr) {
        error = std::string("loudness: no kernel ") + kLoudnessKernel;
        return false;
    }
    p->set_param(native::clip::kQuality, static_cast<float>(kClipQualityOff));
    p->set_param(native::clip::kSoftness, static_cast<float>(curve.softness));
    p->set_param(native::clip::kInput, 0.0f);
    p->set_param(native::clip::kCeiling, 0.0f);
    p->set_param(native::clip::kOutput, 0.0f);
    if (!p->prepare(sample_rate, max_frames, channels_)) {
        error = "loudness: the clip kernel refused the layout";
        return false;
    }
    // PDC stays exact only if the stage adds nothing (ADR-0356 section 16).
    if (p->latency() != 0) {
        error = "loudness: the clip kernel reports latency; the stage must add none";
        return false;
    }
    input_index_ = native::clip::kInput;
    ceiling_index_ = native::clip::kCeiling;
    const auto ramp = static_cast<std::uint32_t>(std::lround(curve.smoothing_ms * 0.001 * sample_rate));
    makeup_db_.set_ramp_samples(ramp);
    wet_.set_ramp_samples(ramp);
    for (auto& v : dry_) v.assign(max_frames_, 0.0f);
    clip_ = std::move(p);
    reset();
    return true;
}

void LoudnessStage::reset() noexcept {
    if (clip_ != nullptr) clip_->reset();
    makeup_db_.reset(0.0);
    wet_.reset(0.0);
    aimed_ = 0.0f;
    asleep_ = true;
    event_count_ = 0;
}

// A new target: the kernel ramps its Input and Ceiling itself (events, not
// set_param, which would jump); the make-up and the fade ramp here.
void LoudnessStage::aim(float loud) noexcept {
    const LoudSettings s = loud_settings(curve_, loud);
    if (asleep_) {
        // Waking from dry: the kernel starts clean and at its target, the
        // fade from 0 keeps the output continuous.
        clip_->reset();
        clip_->set_param(input_index_, static_cast<float>(s.input_db));
        clip_->set_param(ceiling_index_, static_cast<float>(s.ceiling_db));
        asleep_ = false;
    } else {
        // Handed to the next kernel call, at its first sample.
        events_[0] = {0, input_index_, static_cast<float>(s.input_db)};
        events_[1] = {0, ceiling_index_, static_cast<float>(s.ceiling_db)};
        event_count_ = 2;
    }
    makeup_db_.set_target(s.makeup_db);
    wet_.set_target(loud > 0.0f ? 1.0 : 0.0);
    aimed_ = loud;
}

void LoudnessStage::run_chunk(float* const* io, std::uint32_t at, std::uint32_t n) noexcept {
    float* x[2] = {io[0] + at, io[channels_ > 1 ? 1 : 0] + at};
    for (std::uint32_t c = 0; c < channels_; ++c) std::memcpy(dry_[c].data(), x[c], n * sizeof(float));
    const native::AudioBuffers bufs = {x, x, nullptr, channels_, 0, n};
    clip_->process(bufs, events_.data(), event_count_, native::Transport{});
    event_count_ = 0;
    const bool moving = makeup_db_.moving() || wet_.moving();
    double g = db_to_gain(makeup_db_.current());
    double w = wet_.current();
    for (std::uint32_t i = 0; i < n; ++i) {
        if (moving) {
            g = db_to_gain(makeup_db_.next());
            w = wet_.next();
        }
        for (std::uint32_t c = 0; c < channels_; ++c) {
            // A non-finite input reads silence, as the kernel reads it.
            const double dry = std::isfinite(dry_[c][i]) ? static_cast<double>(dry_[c][i]) : 0.0;
            const double y = std::isfinite(x[c][i]) ? static_cast<double>(x[c][i]) * g : dry;
            x[c][i] = static_cast<float>(dry + w * (y - dry));
        }
    }
}

void LoudnessStage::process(float* const* io, std::uint32_t frames, float loud_percent) noexcept {
    if (clip_ == nullptr || frames == 0) return;
    const float loud = sane_percent(loud_percent);
    if (asleep_ && loud == 0.0f) return;  // bypassed to the bit
    if (loud != aimed_ || asleep_) aim(loud);
    for (std::uint32_t at = 0; at < frames;) {
        const std::uint32_t n = std::min(frames - at, max_frames_);
        run_chunk(io, at, n);
        at += n;
    }
    // Back to dry and settled: sleep, so `loud` 0 leaves the buffer untouched.
    if (loud == 0.0f && !wet_.moving() && wet_.current() == 0.0) asleep_ = true;
}

}  // namespace sonora::finisher::modern
