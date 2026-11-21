// SPDX-License-Identifier: GPL-3.0-or-later
//
// Test backend for the separation command (ADR-0328): splits by fixed gains,
// so the stems sum to the input when the gains do, and records its calls.
// A ModelRunner fake for the real model backend is in the test, where the
// tensor layout it checks is.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "sonora/analyze/separation.h"

namespace sonora::analyze {

class FakeSeparationBackend final : public SeparationBackend {
public:
    FakeSeparationBackend(std::string path, std::string model, bool nc,
                          std::vector<std::pair<std::string, float>> stems)
        : path_(std::move(path)), model_(std::move(model)), nc_(nc), stems_(std::move(stems)) {}

    std::string path_id() const override { return path_; }
    std::string model_name() const override { return model_; }
    bool non_commercial() const override { return nc_; }
    std::vector<std::string> stem_names() const override {
        std::vector<std::string> n;
        for (const auto& s : stems_) n.push_back(s.first);
        return n;
    }
    bool separate(const SeparationInput& in, const RunOptions& run, SeparationOutput& out,
                  std::string& error) override {
        ++calls;
        if (run.cancel && run.cancel->load()) {
            error = "cancelled";
            return false;
        }
        out = SeparationOutput{};
        out.channels = in.channels;
        out.frames = in.frames;
        out.sample_rate = in.sample_rate;
        const std::size_t n = static_cast<std::size_t>(in.frames) * static_cast<std::size_t>(in.channels);
        for (const auto& s : stems_) {
            SeparatedStem st;
            st.name = s.first;
            st.samples.resize(n);
            for (std::size_t i = 0; i < n; ++i) st.samples[i] = in.interleaved[i] * s.second;
            out.stems.push_back(std::move(st));
        }
        return true;
    }
    int calls = 0;

private:
    std::string path_, model_;
    bool nc_;
    std::vector<std::pair<std::string, float>> stems_;
};

}  // namespace sonora::analyze
