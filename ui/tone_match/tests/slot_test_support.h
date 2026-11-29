// SPDX-License-Identifier: GPL-3.0-or-later
// Shared by the picker's and the missing-model tests: a scratch folder, the
// suite's small networks, a small WAV, and a session that names plugin files.
#pragma once

#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/sha256.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace slot_test {

namespace fs = std::filesystem;

struct Scratch {
    fs::path dir;
    explicit Scratch(const char* tag) {
        std::error_code ec;
        dir = fs::temp_directory_path(ec) / ("sonora-slot-" + std::string(tag) + "-" + std::to_string(::getpid()));
        fs::remove_all(dir, ec);
        fs::create_directories(dir / "in", ec);
        fs::create_directories(dir / "Session", ec);
    }
    ~Scratch() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    std::string in(const std::string& name) const { return (dir / "in" / name).string(); }
    std::string lib() const { return (dir / "library").string(); }
    std::string session() const { return (dir / "Session").string(); }
};

inline std::string read_all(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

inline void write_all(const std::string& path, const std::string& bytes) {
    fs::create_directories(fs::path(path).parent_path());
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

inline std::string net(const char* name) {
    return read_all(std::string(SONORA_SHELF_TEST_DATA) + "/" + name + ".nam");
}

// A mono PCM16 WAV, 48 kHz, `frames` long, one impulse.
inline std::string wav(std::uint32_t frames) {
    std::string w;
    const auto p32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) w.push_back(static_cast<char>(v >> (8 * i))); };
    const auto p16 = [&](std::uint16_t v) { w.push_back(static_cast<char>(v)); w.push_back(static_cast<char>(v >> 8)); };
    w += "RIFF";
    p32(36 + frames * 2);
    w += "WAVEfmt ";
    p32(16);
    p16(1);
    p16(1);
    p32(48000);
    p32(96000);
    p16(2);
    p16(16);
    w += "data";
    p32(frames * 2);
    for (std::uint32_t i = 0; i < frames; ++i) p16(i == 0 ? 16000 : 0);
    return w;
}

// What a saved state names for `bytes` under `name`; on disk when asked.
inline sonora::model::PluginFileRef plugin_file(const std::string& session, const std::string& name,
                                                const std::string& bytes, bool on_disk) {
    const std::string sha = sonora::sha256_hex(bytes);
    const std::string rel = "Plugin Files/" + sha + "/" + name;
    if (on_disk) write_all(session + "/" + rel, bytes);
    return {rel, sha, bytes.size()};
}

// One track "Guitar" with one insert per entry, each with a saved state
// naming that entry's files.
inline sonora::model::Snapshot document_with(const std::vector<std::vector<sonora::model::PluginFileRef>>& states) {
    sonora::model::Snapshot doc;
    auto edit = std::make_shared<sonora::model::EditState>();
    sonora::model::TrackEdit track;
    track.id = 1;
    track.name = "Guitar";
    sonora::model::Id id = 10;
    for (const auto& files : states) {
        sonora::model::Insert ins;
        ins.id = id;
        ins.slot = static_cast<std::uint8_t>(id - 10);
        ins.plugin.name = "Sonora Amp";
        track.inserts.push_back(ins);
        sonora::model::InsertMix mix;
        mix.insert = id++;
        mix.state = sonora::model::StateRef{"Plugin State/" + std::string(64, 'a') + ".state", std::string(64, 'a'), 1,
                                            files};
        doc.mix.inserts.push_back(mix);
    }
    edit->tracks.push_back(std::make_shared<const sonora::model::TrackEdit>(std::move(track)));
    doc.edit = edit;
    return doc;
}

}  // namespace slot_test
