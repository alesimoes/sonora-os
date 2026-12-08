// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Pitch editor listens to: the region's channels of the file, mixed
// as the engine's tune render mixes them, and a refusal for what it will not
// tune.
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "pitch_take_audio.h"
#include "sonora/wav_writer.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

constexpr std::size_t kFrames = 64;

int reads_the_regions_channels(const std::string& wav) {
    std::vector<float> mono;
    uint32_t rate = 0;
    std::string why;
    // A mono region on a three-channel file hears channel 0 alone.
    CHECK(read_take_mono(wav, 0, kFrames, 1, mono, rate, why));
    CHECK(rate == 48000 && mono.size() == kFrames && mono[0] == 0.5f && mono.back() == 0.5f);
    CHECK(read_take_mono(wav, 8, 16, 2, mono, rate, why));
    CHECK(mono.size() == 16 && mono[0] == 0.375f);
    CHECK(!read_take_mono(wav, 0, kFrames, 4, mono, rate, why) && !why.empty());
    CHECK(!read_take_mono(wav, 1, kFrames, 1, mono, rate, why) && !why.empty());
    return 0;
}

int refuses_what_the_engine_refuses() {
    std::string why;
    CHECK(tunable_channels({{1, 0}}, "Vox", why));
    CHECK(tunable_channels({{1, 0}, {1, 1}}, "Vox", why));
    CHECK(!tunable_channels({{1, 1}}, "Vox", why) && !why.empty());
    CHECK(!tunable_channels({{1, 0}, {2, 1}}, "Vox", why));
    CHECK(!tunable_channels({}, "Vox", why));
    return 0;
}

}  // namespace

int main() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "sonora_ui_pitch_take_audio";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const std::string wav = (dir / "three.wav").string();
    std::vector<float> inter;
    for (std::size_t f = 0; f < kFrames; ++f) inter.insert(inter.end(), {0.5f, 0.25f, -1.0f});
    WavWriter writer;
    CHECK(writer.open(wav, 48000, 3, WavWriter::Format::Float32, 0));
    CHECK(writer.write(inter.data(), kFrames) && writer.close());
    int failed = reads_the_regions_channels(wav);
    failed += refuses_what_the_engine_refuses();
    fs::remove_all(dir);
    return failed == 0 ? 0 : 1;
}
