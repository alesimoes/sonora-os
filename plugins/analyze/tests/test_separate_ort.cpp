// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real ONNX Runtime path of `separate` (ADR-0328), built only when
// SONORA_WITH_ONNX found the library. The model is a tiny graph encoded by
// hand in the test (tiny_onnx.h: stem = gain * input), so there is no weight
// file, no network and no Python. It proves what a fake cannot: that the
// manifest, the digest, the policy, the ORT session, the tensor layout and
// the chunking agree end to end, on a real `.onnx`.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "commands.h"
#include "sonora/json/json.h"
#include "sonora/sha256.h"
#include "sonora/wav_reader.h"
#include "sonora/wav_writer.h"
#include "tiny_onnx.h"

namespace {

namespace fs = std::filesystem;
using namespace sonora::analyze::app;

int g_failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

constexpr std::int64_t kSegment = 8192;
constexpr std::size_t kFrames = 66150;  // 1.5 s: several overlapped chunks

int separate(const std::vector<std::string>& a) {
    std::atomic<bool> cancel{false};
    return run_separate_command(a, cancel);
}

std::string manifest(const std::string& sha, std::size_t size) {
    return "{\"schema\":1,\"models\":[{\"name\":\"tiny\",\"version\":\"1\",\"file\":\"tiny.onnx\","
           "\"url\":\"https://example.invalid/tiny\",\"sha256\":\"" + sha + "\",\"size_bytes\":" + std::to_string(size) + ","
           "\"licence\":\"CC-BY-NC-4.0\",\"licence_url\":\"https://example.invalid/l\",\"weights_status\":\"non_commercial\","
           "\"training_data_note\":\"synthetic test graph\",\"card\":\"brain/models/tiny.md\",\"onnx_opset\":13,"
           "\"input\":{\"sample_rate\":44100,\"channels\":2,\"layout\":\"waveform_stems_v1\"},\"outputs\":[\"y\"],"
           "\"ort_min_api\":1,\"attribution\":\"test\",\"stems\":[\"vocals\",\"other\"],"
           "\"segment_samples\":" + std::to_string(kSegment) + "}]}";
}

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / ("sonora_separate_ort_" + std::to_string(std::rand()));
    fs::create_directories(dir / "cards/brain/models");
    const std::string model = tiny_onnx::gain_stems_model({0.7f, 0.3f}, kSegment);
    std::ofstream(dir / "tiny.onnx", std::ios::binary) << model;
    std::ofstream(dir / "m.json") << manifest(sonora::sha256_hex(model), model.size());
    std::ofstream(dir / "cards/brain/models/tiny.md") << "# tiny\nLabel: personal / non-commercial use\n";

    std::vector<float> x(kFrames * 2);
    for (std::size_t i = 0; i < kFrames; ++i) {
        x[i * 2] = 0.5f * static_cast<float>(std::sin(2.0 * M_PI * 440.0 * i / 44100.0));
        x[i * 2 + 1] = 0.3f * static_cast<float>(std::sin(2.0 * M_PI * 660.0 * i / 44100.0));
    }
    {
        sonora::WavWriter w;
        check(w.open((dir / "in.wav").string(), 44100, 2, sonora::WavWriter::Format::Float32, 0) && w.write(x.data(), kFrames) && w.close(), "fixture");
    }
    const std::vector<std::string> base{(dir / "in.wav").string(), "--method", "model", "--manifest", (dir / "m.json").string(),
                                        "--models-dir", dir.string(), "--cards-root", (dir / "cards").string()};
    auto with = [&](std::vector<std::string> extra) {
        std::vector<std::string> a = base;
        a.insert(a.end(), extra.begin(), extra.end());
        return a;
    };

    check(separate(with({"--out-dir", (dir / "refused").string()})) == 1, "the nc switch is off: refused");
    check(!fs::exists(dir / "refused"), "nothing written when refused");

    const int rc = separate(with({"--out-dir", (dir / "out").string(), "--allow-non-commercial-models", "--out", (dir / "r.json").string()}));
    check(rc == 0, "real ORT run exits 0");
    sonora::json::Value r;
    std::ifstream rf(dir / "r.json");
    std::stringstream ss;
    ss << rf.rdbuf();
    sonora::json::Error je;
    check(sonora::json::parse(ss.str(), r, je), "report parses");
    check(r.find("path") && r.find("path")->text() == "model" && r.find("label") && r.find("label")->text() == "NC model", "report: model path and the NC label");
    check(r.find("non_commercial_models_used") && r.find("non_commercial_models_used")->items().size() == 1, "report lists the nc model");

    const float gain[2] = {0.7f, 0.3f};
    const char* names[2] = {"vocals", "other"};
    for (int s = 0; s < 2; ++s) {
        sonora::WavReader rd;
        std::string err;
        const std::string path = (dir / "out" / (std::string("in.") + names[s] + ".wav")).string();
        if (!rd.open(path, err) || rd.frames() != static_cast<std::int64_t>(kFrames)) {
            check(false, "stem file opens with the input's length");
            continue;
        }
        std::vector<float> y(kFrames * 2);
        rd.read(0, static_cast<std::int64_t>(kFrames), y.data());
        double worst = 0;
        for (std::size_t i = 0; i < y.size(); ++i) worst = std::max(worst, std::fabs(double(y[i]) - gain[s] * x[i]));
        std::fprintf(stderr, "  %s: max error vs gain*input %.2e\n", names[s], worst);
        check(worst < 1e-5, "the ORT stem equals gain * input (chunked, cross-faded)");
    }

    // The file on disk no longer matches the manifest: an error, not hpss.
    std::ofstream(dir / "tiny.onnx", std::ios::binary | std::ios::app) << "x";
    check(separate({(dir / "in.wav").string(), "--manifest", (dir / "m.json").string(), "--models-dir", dir.string(),
                    "--cards-root", (dir / "cards").string(), "--allow-non-commercial-models", "--out-dir", (dir / "o2").string()}) == 1,
          "a changed model file is exit 1 in auto mode, never a quiet fallback");

    std::error_code ec;
    fs::remove_all(dir, ec);
    if (g_failures) return 1;
    std::puts("separate ort: ok");
    return 0;
}
