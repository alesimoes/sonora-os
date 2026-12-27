// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fourteen stages with nothing in them but a delay and a gain: what the
// contract is tested against, and what an editor or an analysis can be built
// on before every real stage exists.
#pragma once

#include <memory>
#include <vector>

#include "sonora/mastering2/stage.h"
#include "sonora/native/mastering2.h"
#include "sonora/native/processor_base.h"

namespace m2_test {

constexpr std::uint32_t kFakeGain = 1;

inline const sonora::native::Descriptor& fake_descriptor() {
    using namespace sonora::native;
    static const ParamInfo params[] = {
        kBypassParam,
        {"gain", "Gain", Unit::Decibel, Taper::Linear, -24.0f, 24.0f, 0.0f, 0.0f, true, false, false, "%.1f dB",
         nullptr, 0},
    };
    static const Descriptor d = {"org.sonora.test.fake", "Fake", "Utility", 1, params, 2, 1, 2, false};
    return d;
}

class FakeProcessor final : public sonora::native::ProcessorBase {
public:
    explicit FakeProcessor(std::uint32_t delay_at_48k)
        : ProcessorBase(fake_descriptor()), delay_48k_(delay_at_48k) {}

protected:
    bool on_prepare() override {
        const auto n = static_cast<std::uint32_t>(delay_48k_ * sample_rate() / 48000.0);
        for (auto& l : line_) l.assign(n + 1, 0.0f);
        set_latency(n);
        return true;
    }
    void on_reset() noexcept override {
        for (auto& l : line_)
            for (float& v : l) v = 0.0f;
        pos_ = 0;
    }
    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const auto len = static_cast<std::uint32_t>(line_[0].size());
        for (std::uint32_t i = 0; i < frames; ++i) {
            const float g = static_cast<float>(std::pow(10.0, smoother(kFakeGain).next() / 20.0));
            const std::uint32_t read = (pos_ + 1) % len;
            for (std::uint32_t c = 0; c < channels(); ++c) {
                line_[c][pos_] = in[c][i];
                out[c][i] = line_[c][read] * g;
            }
            pos_ = read;
        }
    }

private:
    std::uint32_t delay_48k_;
    std::vector<float> line_[2];
    std::uint32_t pos_ = 0;
};

class FakeConsole {
public:
    // Stage s delays by 10 s samples at 48 kHz; analysis and output have none.
    FakeConsole() {
        using namespace sonora::native::mastering2;
        for (std::uint32_t s = 0; s < kStages; ++s) {
            const bool measures_only = s == kStageAnalysis || s == kStageOutput;
            stages.emplace_back(measures_only ? nullptr : std::make_unique<FakeProcessor>(10 * s));
        }
    }
    bool prepare(double fs, std::uint32_t block) {
        for (auto& s : stages)
            if (!s.prepare(fs, block, 2)) return false;
        return true;
    }
    std::uint32_t latency() const {
        std::uint32_t n = 0;
        for (const auto& s : stages) n += s.latency();
        return n;
    }
    // In place, in blocks; before(at) runs ahead of each block.
    template <class F>
    void run(std::vector<std::vector<float>>& x, std::uint32_t block, F before) {
        for (std::size_t at = 0; at + block <= x[0].size(); at += block) {
            before(at);
            float* io[2] = {x[0].data() + at, x[1].data() + at};
            for (auto& s : stages) s.process(io, block, {});
        }
    }

    std::vector<sonora::native::mastering2::Stage> stages;
};

}  // namespace m2_test
