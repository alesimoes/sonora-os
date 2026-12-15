// SPDX-License-Identifier: GPL-3.0-or-later
//
// dsp_guitar_layer_files (plan §4): the render lands under Audio Files/ as a
// WAV and its sidecar, named "<source> Layer" and numbered rather than
// overwriting, the sidecar is the document with its render; and a render that
// fails at any write or rename (a full disk) leaves no file and the document
// as it was.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

#include "gl_render_files.h"
#include "sonora/api/fake_guitar_layer.h"
#include "sonora/audio_file_reader.h"

using namespace sonora::analyze::guitar_layer;
namespace api = sonora::api;
namespace fs = std::filesystem;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

// A file system in memory that fails its `fail_at`-th call that writes.
class FakeOps final : public LayerFileOps {
public:
    explicit FakeOps(int fail_at) : fail_at_(fail_at) {}
    std::set<std::string> files;

    bool exists(const std::string& p) override { return files.count(p) > 0; }
    bool make_dir(const std::string&, std::string&) override { return true; }
    bool write_wav(const std::string& p, const std::vector<float>&, std::uint32_t, std::uint64_t,
                   std::string& error) override {
        return step(p, error);
    }
    bool write_text(const std::string& p, const std::string&, std::string& error) override { return step(p, error); }
    bool publish(const std::string& from, const std::string& to, std::string& error) override {
        if (!files.count(from)) return error = "no " + from, false;
        if (files.count(to)) return error = to + ": exists", false;
        // A rename that fails moves nothing.
        if (++calls_ == fail_at_) return error = to + ": no space left on device", false;
        files.erase(from);
        files.insert(to);
        return true;
    }
    void remove(const std::string& p) override { files.erase(p); }

private:
    bool step(const std::string& p, std::string& error) {
        if (++calls_ == fail_at_) {
            // A full disk can leave a part written.
            files.insert(p);
            error = p + ": no space left on device";
            return false;
        }
        files.insert(p);
        return true;
    }
    int fail_at_;
    int calls_ = 0;
};

void every_failure_leaves_nothing() {
    for (int at = 1; at <= 4; ++at) {
        FakeOps ops(at);
        api::LayerAnalysis a = api::testing::fake_layer_analysis();
        const api::LayerAnalysis before = a;
        std::string error;
        CHECK(!write_layer_files("/session", a, std::vector<float>(96000, 0.0f), 0, error, ops));
        CHECK(error.find("no space") != std::string::npos);
        CHECK(ops.files.empty());
        CHECK(a == before);
    }
    FakeOps ok(0);
    api::LayerAnalysis a = api::testing::fake_layer_analysis();
    std::string error;
    CHECK(write_layer_files("/session", a, std::vector<float>(96000, 0.0f), 0, error, ok));
    CHECK(ok.files.size() == 2);
    CHECK(a.render.audio_file == "Audio Files/Gtr Bus Layer.wav");
}

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void real_files_and_numbering() {
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / "sonora-guitar-layer-files-test";
    fs::remove_all(dir, ec);
    std::vector<float> mono(96000);
    for (std::size_t i = 0; i < mono.size(); ++i) mono[i] = float(i % 100) * 0.001f;
    api::LayerAnalysis a = api::testing::fake_layer_analysis();
    std::string error;
    CHECK(write_layer_files(dir.string(), a, mono, 48000 * 10, error));
    CHECK(a.render.track_name == "Gtr Bus Layer");
    CHECK(fs::exists(dir / a.render.audio_file) && fs::exists(dir / a.render.sidecar));
    api::LayerAnalysis back;
    CHECK(api::decode_layer_analysis(read(dir / a.render.sidecar), back, error) && back == a);
    sonora::AudioFileReader r;
    CHECK(r.open((dir / a.render.audio_file).string(), error));
    CHECK(r.channels() == 1 && r.frames() == 96000 && r.sample_rate() == 48000);
    CHECK(r.time_reference() == 48000u * 10u);
    // Re-render: a new name, the first file untouched.
    api::LayerAnalysis again = back;
    CHECK(write_layer_files(dir.string(), again, mono, 0, error));
    CHECK(again.render.audio_file == "Audio Files/Gtr Bus Layer 2.wav");
    CHECK(again.render.track_name == "Gtr Bus Layer");
    for (const auto& e : fs::directory_iterator(dir / "Audio Files"))
        CHECK(e.path().extension() != ".partial");
    fs::remove_all(dir, ec);
}

void publish_never_replaces() {
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / "sonora-guitar-layer-publish-test";
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    { std::ofstream(dir / "a.partial") << "new"; }
    { std::ofstream(dir / "a") << "old"; }
    std::string error;
    CHECK(!disk_file_ops().publish((dir / "a.partial").string(), (dir / "a").string(), error));
    CHECK(read(dir / "a") == "old");
    CHECK(disk_file_ops().publish((dir / "a.partial").string(), (dir / "b").string(), error));
    CHECK(read(dir / "b") == "new" && !fs::exists(dir / "a.partial"));
    fs::remove_all(dir, ec);
}

void stems_are_file_safe() {
    CHECK(layer_stem("Gtr/Bus: L") == "Gtr_Bus_ L Layer");
    CHECK(layer_stem("") == "Guitar Layer");
    CHECK(layer_stem("Gtr. ") == "Gtr Layer");
}

}  // namespace

int main() {
    every_failure_leaves_nothing();
    publish_never_replaces();
    real_files_and_numbering();
    stems_are_file_safe();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
