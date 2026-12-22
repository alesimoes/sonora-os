// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/loudness_match.h"

#include "sonora/dsp/loudness.h"

#include <algorithm>
#include <cmath>

namespace sonora::finisher {

bool ShortTermLoudness::prepare(double rate, std::uint32_t channels) {
    if (!(rate > 0.0) || channels == 0 || channels > kMaxChannels) return false;
    channels_ = channels;
    dsp::k_weighting(rate, k1_, k2_);
    blocks_ = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(std::lround(3.0 * rate / kSubLen)));
    ring_.assign(blocks_, 0.0);
    reset();
    return true;
}

void ShortTermLoudness::reset() noexcept SONORA_RT {
    for (auto& s : s1_) s.reset();
    for (auto& s : s2_) s.reset();
    std::fill(ring_.begin(), ring_.end(), 0.0);
    sub_sum_ = 0.0;
    sub_fill_ = pos_ = 0;
    lufs_ = kFloor;
}

void ShortTermLoudness::process(const float* const* in, std::uint32_t frames) noexcept SONORA_RT {
    for (std::uint32_t i = 0; i < frames; ++i) {
        double e = 0.0;
        for (std::uint32_t c = 0; c < channels_; ++c) {
            double y = s2_[c].tick(k2_, s1_[c].tick(k1_, static_cast<double>(in[c][i])));
            if (!std::isfinite(y)) {
                // A non-finite sample would stay in the filters and in the
                // 3 s ring: reset the state, count the sample as silence.
                s1_[c].reset();
                s2_[c].reset();
                y = 0.0;
            }
            e += y * y;  // unit channel weights: L, R and mono alike
        }
        sub_sum_ += std::isfinite(e) ? e : 0.0;  // y*y can overflow
        if (++sub_fill_ < kSubLen) continue;
        ring_[pos_] = sub_sum_ / kSubLen;
        pos_ = (pos_ + 1) % blocks_;
        sub_sum_ = 0.0;
        sub_fill_ = 0;
        // Recomputed, not run: no drift over a long programme (about 9 adds
        // per sample at 48 kHz).
        double sum = 0.0;
        for (double v : ring_) sum += v;
        const double ms = sum / blocks_;
        lufs_ = ms > 1e-20 ? -0.691 + 10.0 * std::log10(ms) : kFloor;
    }
}

bool LoudnessMatch::prepare(double rate, std::uint32_t channels, std::uint32_t max_frames, std::uint32_t delay) {
    if (!dry_.prepare(rate, channels) || !wet_.prepare(rate, channels) || max_frames == 0) return false;
    channels_ = channels;
    delay_ = delay;
    slew_per_grid_ = kSlewDbPerSecond * static_cast<double>(kGrid) / rate;
    ring_.assign(channels, std::vector<float>(static_cast<std::size_t>(delay) + 1, 0.0f));
    aligned_.assign(channels, std::vector<float>(max_frames, 0.0f));
    gain_.assign(max_frames, 1.0f);
    reset();
    return true;
}

void LoudnessMatch::reset() noexcept SONORA_RT {
    dry_.reset();
    wet_.reset();
    for (auto& r : ring_) std::fill(r.begin(), r.end(), 0.0f);
    std::fill(gain_.begin(), gain_.end(), 1.0f);
    ring_pos_ = 0;
    tick_ = 0;
    target_db_ = gain_db_ = 0.0;
    lin_ = lin_goal_ = 1.0;
    step_ = 0.0;
}

void LoudnessMatch::on_grid() noexcept SONORA_RT {
    const double d = dry_.lufs(), w = wet_.lufs();
    if (d > gate_lufs_ && w > gate_lufs_) target_db_ = std::clamp(d - w, -kMaxDb, kMaxDb);
    const double move = std::clamp(target_db_ - gain_db_, -slew_per_grid_, slew_per_grid_);
    gain_db_ = std::fabs(target_db_ - gain_db_) < 1e-9 ? target_db_ : gain_db_ + move;
    lin_goal_ = gain_db_ == 0.0 ? 1.0 : std::pow(10.0, gain_db_ / 20.0);
    step_ = (lin_goal_ - lin_) / static_cast<double>(kGrid);
}

void LoudnessMatch::process(const float* const* dry, const float* const* wet, std::uint32_t frames) noexcept SONORA_RT {
    const std::uint32_t len = delay_ + 1;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const std::uint32_t read = (ring_pos_ + 1) % len;  // written `delay` samples ago
        for (std::uint32_t c = 0; c < channels_; ++c) {
            ring_[c][ring_pos_] = dry[c][i];
            aligned_[c][i] = ring_[c][read];
        }
        ring_pos_ = read;
    }
    const float* d[ShortTermLoudness::kMaxChannels];
    const float* w[ShortTermLoudness::kMaxChannels];
    std::uint32_t i = 0;
    while (i < frames) {
        const std::uint32_t seg = std::min(frames - i, kGrid - (tick_ & (kGrid - 1)));
        for (std::uint32_t c = 0; c < channels_; ++c) {
            d[c] = aligned_[c].data() + i;
            w[c] = wet[c] + i;
        }
        dry_.process(d, seg);
        wet_.process(w, seg);
        for (std::uint32_t k = 0; k < seg; ++k) {
            lin_ += step_;
            gain_[i + k] = static_cast<float>(lin_);
        }
        i += seg;
        tick_ += seg;
        if ((tick_ & (kGrid - 1)) == 0) {
            lin_ = lin_goal_;  // the ramp ends exactly where it aimed
            on_grid();
        }
    }
}

}  // namespace sonora::finisher
