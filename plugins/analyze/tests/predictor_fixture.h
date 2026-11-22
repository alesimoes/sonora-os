// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared by the predictor tests: a reference FeatureSet with a few values set,
// a manifest entry for a `param_mlp_v1` model written to a scratch directory,
// and a `check`. No model file in the repository: a test writes its own bytes.
#pragma once

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tone_features.h"
#include "sonora/sha256.h"

namespace predictor_fixture {

inline int& failures() {
    static int n = 0;
    return n;
}

inline void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
        ++failures();
    }
}

// The guitar profile's families, with a handful of valid values so the
// feature vector is not all zeros.
inline sonora::analyze::FeatureSet reference_features() {
    using namespace sonora::analyze;
    FeatureSet s = make_feature_set(guitar_profile().families);
    double x = 0.1;
    for (auto& f : s.families)
        for (auto& v : f.values) {
            for (double& n : v.values) {
                n = x;
                x += 0.07;
            }
            v.valid = true;
        }
    return s;
}

inline std::string manifest_json(const std::string& name, const std::string& file, const std::string& sha,
                                 std::size_t size, const std::string& layout = "param_mlp_v1") {
    return "{\"schema\":1,\"models\":[{\"name\":\"" + name + "\",\"version\":\"1\",\"file\":\"" + file +
           "\",\"url\":\"https://example.invalid/m\",\"sha256\":\"" + sha + "\",\"size_bytes\":" + std::to_string(size) +
           ",\"licence\":\"CC0-1.0\",\"licence_url\":\"https://example.invalid/l\",\"weights_status\":\"cleared\","
           "\"training_data_note\":\"synthetic test graph\",\"card\":\"brain/models/" + name +
           ".md\",\"onnx_opset\":13,\"input\":{\"sample_rate\":48000,\"channels\":1,\"layout\":\"" + layout +
           "\"},\"outputs\":[\"y\"],\"ort_min_api\":1,\"attribution\":\"test\"}]}";
}

// Writes `bytes` as `<dir>/<file>` and a manifest naming it `name`; returns
// the manifest's path.
inline std::string write_model(const std::filesystem::path& dir, const std::string& name, const std::string& file,
                               const std::string& bytes, const std::string& layout = "param_mlp_v1") {
    std::filesystem::create_directories(dir);
    std::ofstream(dir / file, std::ios::binary) << bytes;
    const std::filesystem::path m = dir / (name + ".manifest.json");
    std::ofstream(m) << manifest_json(name, file, sonora::sha256_hex(bytes), bytes.size(), layout);
    return m.string();
}

}  // namespace predictor_fixture
