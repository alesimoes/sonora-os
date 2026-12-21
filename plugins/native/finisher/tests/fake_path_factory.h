// SPDX-License-Identifier: GPL-3.0-or-later
//
// A PathFactory that records what it was asked to build and hands back
// fakes, so path tests need no native kernel library:
//   - any listed kind: a unity pass-through with no latency;
//   - "fake.delay.N": a pure delay of N samples that reports N (a kernel
//     with latency, e.g. an oversampler or a linear-phase crossover);
//   - "fake.nan": writes NaN, a kernel fault the runner must contain.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "sonora/finisher/path_factory.h"

namespace finisher_test {

class PassThrough : public sonora::native::Processor {
public:
    const sonora::native::Descriptor& descriptor() const noexcept override {
        static const sonora::native::Descriptor d = {"org.sonora.test.pass", "Pass", "Utility", 1, nullptr, 0, 1, 2,
                                                     false};
        return d;
    }
    bool prepare(double, std::uint32_t, std::uint32_t) override { return true; }
    void reset() noexcept override {}
    std::uint32_t latency() const noexcept override { return 0; }
    void process(const sonora::native::AudioBuffers& io, const sonora::native::ParamEvent*, std::uint32_t,
                 const sonora::native::Transport&) noexcept override {
        for (std::uint32_t c = 0; c < io.channels; ++c)
            if (io.out[c] != io.in[c]) std::memcpy(io.out[c], io.in[c], io.frames * sizeof(float));
    }
    float param(std::uint32_t) const noexcept override { return 0.0f; }
    bool set_param(std::uint32_t, float) noexcept override { return false; }
};

class Delay final : public PassThrough {
public:
    explicit Delay(std::uint32_t n) : n_(n) {}
    bool prepare(double, std::uint32_t, std::uint32_t channels) override {
        for (std::uint32_t c = 0; c < 2; ++c) line_[c].assign(n_ + 1, 0.0f);
        (void)channels;
        return true;
    }
    void reset() noexcept override {
        for (auto& l : line_) std::fill(l.begin(), l.end(), 0.0f);
        pos_ = 0;
    }
    std::uint32_t latency() const noexcept override { return n_; }
    void process(const sonora::native::AudioBuffers& io, const sonora::native::ParamEvent*, std::uint32_t,
                 const sonora::native::Transport&) noexcept override {
        const std::uint32_t len = n_ + 1;
        std::uint32_t pos = pos_;
        for (std::uint32_t c = 0; c < io.channels; ++c) {
            pos = pos_;
            for (std::uint32_t i = 0; i < io.frames; ++i) {
                line_[c][pos] = io.in[c][i];
                io.out[c][i] = line_[c][(pos + 1) % len];
                pos = (pos + 1) % len;
            }
        }
        pos_ = pos;
    }

private:
    std::uint32_t n_;
    std::vector<float> line_[2];
    std::uint32_t pos_ = 0;
};

class NanWriter final : public PassThrough {
public:
    void process(const sonora::native::AudioBuffers& io, const sonora::native::ParamEvent*, std::uint32_t,
                 const sonora::native::Transport&) noexcept override {
        for (std::uint32_t c = 0; c < io.channels; ++c)
            for (std::uint32_t i = 0; i < io.frames; ++i) io.out[c][i] = std::numeric_limits<float>::quiet_NaN();
    }
};

class FakePathFactory final : public sonora::finisher::PathFactory {
public:
    explicit FakePathFactory(std::vector<std::string> kinds = {}) : kinds_(std::move(kinds)) {}
    bool knows(std::string_view kind) const override {
        return std::find(kinds_.begin(), kinds_.end(), kind) != kinds_.end() || kind.rfind("fake.", 0) == 0;
    }
    std::unique_ptr<sonora::native::Processor> create(std::string_view kind) override {
        if (!knows(kind)) return nullptr;
        built.emplace_back(kind);
        constexpr std::string_view delay = "fake.delay.";
        if (kind.rfind(delay, 0) == 0)
            return std::make_unique<Delay>(
                static_cast<std::uint32_t>(std::strtoul(std::string(kind.substr(delay.size())).c_str(), nullptr, 10)));
        if (kind == "fake.nan") return std::make_unique<NanWriter>();
        return std::make_unique<PassThrough>();
    }
    std::vector<std::string> built;

private:
    std::vector<std::string> kinds_;
};

}  // namespace finisher_test
