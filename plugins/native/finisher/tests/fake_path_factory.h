// SPDX-License-Identifier: GPL-3.0-or-later
//
// A PathFactory that records what it was asked to build and hands back a
// unity pass-through, so path tests need no native kernel library.
#pragma once

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "sonora/finisher/path_factory.h"

namespace finisher_test {

class PassThrough final : public sonora::native::Processor {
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

class FakePathFactory final : public sonora::finisher::PathFactory {
public:
    explicit FakePathFactory(std::vector<std::string> kinds) : kinds_(std::move(kinds)) {}
    bool knows(std::string_view kind) const override {
        return std::find(kinds_.begin(), kinds_.end(), kind) != kinds_.end();
    }
    std::unique_ptr<sonora::native::Processor> create(std::string_view kind) override {
        if (!knows(kind)) return nullptr;
        built.emplace_back(kind);
        return std::make_unique<PassThrough>();
    }
    std::vector<std::string> built;

private:
    std::vector<std::string> kinds_;
};

}  // namespace finisher_test
