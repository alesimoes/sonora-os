// SPDX-License-Identifier: GPL-3.0-or-later
//
// The bundles' amp has a second file slot, "ir": a WAV is read, carried in the
// state as a path, put back by it, and cleared by an empty path. A state from
// before the slot loads.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "sonora/native/amp.h"
#include "sonora/native/files.h"
#include "sonora/native/state.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

void put(std::ofstream& f, std::uint32_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) f.put(static_cast<char>((v >> (8 * i)) & 0xff));
}

// Mono PCM16, one click.
void write_wav(const std::string& path) {
    std::ofstream f(path, std::ios::binary);
    f << "RIFF";
    put(f, 36 + 200, 4);
    f << "WAVEfmt ";
    put(f, 16, 4);
    put(f, 1, 2);
    put(f, 1, 2);
    put(f, 48000, 4);
    put(f, 96000, 4);
    put(f, 2, 2);
    put(f, 16, 2);
    f << "data";
    put(f, 200, 4);
    for (int i = 0; i < 100; ++i) put(f, i == 0 ? 16000 : 0, 2);
}

}  // namespace

int main() {
    using namespace sonora::native;
    const auto dir = std::filesystem::temp_directory_path() / "sonora_amp_ir_test";
    std::filesystem::create_directories(dir);
    const std::string wav = (dir / "click.wav").string();
    write_wav(wav);

    CHECK(make_amp_plugin()->files()->slot_count() == 1);
    auto amp = make_amp_bundle();
    FileSlots* files = amp->files();
    CHECK(files->slot_count() == 2 && std::string(files->slot(0).id) == "model" &&
          std::string(files->slot(1).id) == "ir" && std::string(files->slot(1).extensions) == "wav");
    std::string error;
    CHECK(files->load(1, wav, error) && files->path(1) == wav && files->path(0).empty());
    CHECK(!files->load(1, (dir / "missing.wav").string(), error) && !error.empty() && files->path(1) == wav);

    const std::string state = save_state(*amp);
    auto again = make_amp_bundle();
    CHECK(load_state(*again, state, error) && again->files()->path(1) == wav);
    CHECK(load_state(*again, R"({"processor":"org.sonora.amp","state_version":3,"params":{}})", error));
    CHECK(again->files()->path(1).empty());
    std::filesystem::remove_all(dir);
    std::printf("amp ir file: ok\n");
    return 0;
}
