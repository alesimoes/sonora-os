// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the shared library's tests share: the check macro, a scratch folder
// that is removed again, and small files written on the spot (no third-party
// audio or capture is used: the captures are the repository's own test
// networks, the responses are generated).
#pragma once

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace library_test {

namespace fs = std::filesystem;

struct Scratch {
    fs::path dir;
    explicit Scratch(const char* tag) {
        std::random_device rd;
        dir = fs::temp_directory_path() / (std::string("sonora-tonelib-") + tag + "-" + std::to_string(rd()));
        fs::create_directories(dir);
    }
    ~Scratch() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    std::string path(const std::string& name) const { return (dir / name).string(); }
};

inline std::string read_all(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

inline void write_all(const std::string& path, const std::string& bytes) {
    fs::create_directories(fs::path(path).parent_path());
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

// A 16-bit PCM WAV: a decaying click train, `seconds` long.
inline std::string wav_bytes(double seconds, std::uint32_t rate, std::uint16_t channels, std::uint16_t format = 1) {
    const std::uint32_t frames = static_cast<std::uint32_t>(seconds * rate);
    const std::uint32_t data = frames * channels * 2;
    std::string out;
    const auto u32 = [&](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
    };
    const auto u16 = [&](std::uint16_t v) {
        out.push_back(static_cast<char>(v & 0xff));
        out.push_back(static_cast<char>(v >> 8));
    };
    out += "RIFF";
    u32(36 + data);
    out += "WAVEfmt ";
    u32(16);
    u16(format);
    u16(channels);
    u32(rate);
    u32(rate * channels * 2);
    u16(static_cast<std::uint16_t>(channels * 2));
    u16(16);
    out += "data";
    u32(data);
    double level = 20000.0;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const std::uint16_t s = static_cast<std::uint16_t>(static_cast<std::int16_t>(i % 7 == 0 ? level : 0.0));
        for (std::uint16_t c = 0; c < channels; ++c) u16(s);
        level *= 0.999;
    }
    return out;
}

}  // namespace library_test
