// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeValveStage: the ValveStageApi stand-in for host and processor tests
// (ADR-0357). A fixed whole-sample delay and the real stage's level
// semantics, linear: with auto level on the reference sine comes back at
// its own level (unity), with it off the drive is heard as gain. So
// a test can check gain staging, parameter plumbing and latency reporting
// without depending on the valve's sound. Header-only; sized in prepare,
// real-time safe like the real stage.
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

#include "sonora/dsp/valve_stage.h"

namespace sonora::dsp {

class FakeValveStage final : public ValveStageApi {
public:
    explicit FakeValveStage(std::uint32_t latency = 0) : latency_(latency) {}

    bool prepare(double sample_rate, std::uint32_t max_block, std::uint32_t oversample_factor) override {
        const std::uint32_t f = oversample_factor;
        if (!(sample_rate > 0.0) || max_block == 0 || !(f == 1 || f == 2 || f == 4 || f == 8)) return false;
        line_.assign(static_cast<std::size_t>(latency_) + 1, 0.0f);
        prepared_ = true;
        reset();
        return true;
    }
    void reset() noexcept SONORA_RT override {
        for (float& v : line_) v = 0.0f;
        pos_ = 0;
    }
    void process(float* io, std::uint32_t n) noexcept SONORA_RT override {
        if (!prepared_) return;
        const auto size = static_cast<std::uint32_t>(line_.size());
        for (std::uint32_t i = 0; i < n; ++i) {
            const float x = std::isfinite(io[i]) ? io[i] : 0.0f;
            line_[pos_] = x;
            const std::uint32_t read = (pos_ + 1) % size;  // latency_ samples ago
            io[i] = static_cast<float>(line_[read] * gain_);
            pos_ = read;
        }
    }
    void set_drive_db(double db) noexcept SONORA_RT override {
        if (std::isfinite(db)) drive_gain_ = std::exp(db * (std::log(10.0) / 20.0));
        gain_ = auto_level_ ? 1.0 : drive_gain_;
    }
    void set_bias(double bias) noexcept SONORA_RT override { bias_ = bias; }
    void set_reference_level_dbfs(double dbfs) noexcept SONORA_RT override { ref_dbfs_ = dbfs; }
    void set_auto_level(bool on) noexcept SONORA_RT override {
        auto_level_ = on;
        gain_ = auto_level_ ? 1.0 : drive_gain_;
    }
    std::uint32_t latency_samples() const noexcept override { return latency_; }

    // What the setters received, for a host test's assertions; gain() is
    // the gain process() applies.
    double drive_gain() const noexcept { return drive_gain_; }
    double gain() const noexcept { return gain_; }
    double bias() const noexcept { return bias_; }
    double reference_level_dbfs() const noexcept { return ref_dbfs_; }
    bool auto_level() const noexcept { return auto_level_; }

private:
    std::uint32_t latency_ = 0;
    std::vector<float> line_;
    std::uint32_t pos_ = 0;
    bool prepared_ = false;
    double gain_ = 1.0, drive_gain_ = 1.0, bias_ = 0.0, ref_dbfs_ = -18.0;
    bool auto_level_ = true;
};

}  // namespace sonora::dsp
