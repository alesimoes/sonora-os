// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio_taps.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace sonora::phone {

namespace {

constexpr uint64_t kOpenRetryNs = 2'000'000'000;
constexpr uint64_t kJoinCheckNs = 500'000'000;
constexpr double kTwoPi = 6.283185307179586;

}  // namespace

ToneTap::ToneTap(uint32_t rate) : rate_(rate) {}

void ToneTap::maintain(uint64_t now_ns) {
    if (start_ns_ == 0) start_ns_ = now_ns;
    now_ns_ = now_ns;
}

std::size_t ToneTap::read(float* interleaved, std::size_t frames) {
    if (start_ns_ == 0) return 0;
    const uint64_t due = (now_ns_ - start_ns_) * rate_ / 1'000'000'000;
    const std::size_t n = static_cast<std::size_t>(std::min<uint64_t>(frames, due - std::min(due, produced_)));
    const double step = kTwoPi * 440.0 / rate_;
    for (std::size_t i = 0; i < n; ++i) {
        const float v = static_cast<float>(0.25 * std::sin(phase_));
        interleaved[2 * i] = v;
        interleaved[2 * i + 1] = v;
        phase_ += step;
        if (phase_ > kTwoPi) phase_ -= kTwoPi;
    }
    produced_ += n;
    return n;
}

JackAudioTap::JackAudioTap() : tap_(JackTap::Options{}) {}

void JackAudioTap::maintain(uint64_t now_ns) {
    if (!tap_.is_open()) {
        if (now_ns < next_try_ns_) return;
        next_try_ns_ = now_ns + kOpenRetryNs;
        std::string error;
        if (!tap_.open(error)) return;
    }
    if (now_ns < next_join_ns_) return;
    next_join_ns_ = now_ns + kJoinCheckNs;
    tap_.maintain();
}

std::size_t JackAudioTap::read(float* interleaved, std::size_t frames) {
    return tap_.read(interleaved, frames);
}

}  // namespace sonora::phone
