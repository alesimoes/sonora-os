// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/drumkit/kit_file.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "kit_json.h"
#include "sonora/platform/file.h"

namespace sonora::drumkit {
namespace fs = std::filesystem;

namespace {

constexpr std::uint16_t kFloatFormat = 3;
// Everything before the audio in a file write_kit() made: read_kit_info()
// reads this much first.
constexpr std::size_t kHeadBytes = kMaxKitJsonBytes + 1024;

void put16(std::string& b, std::uint32_t v) {
    b.push_back(static_cast<char>(v & 0xFF));
    b.push_back(static_cast<char>((v >> 8) & 0xFF));
}
void put32(std::string& b, std::uint32_t v) {
    put16(b, v & 0xFFFF);
    put16(b, v >> 16);
}
std::uint32_t byte_at(std::string_view b, std::size_t i) { return static_cast<unsigned char>(b[i]); }
std::uint32_t get16(std::string_view b, std::size_t i) { return byte_at(b, i) | (byte_at(b, i + 1) << 8); }
std::uint32_t get32(std::string_view b, std::size_t i) { return get16(b, i) | (get16(b, i + 2) << 16); }

struct Container {
    bool have_fmt = false, have_json = false, have_data = false;
    std::uint32_t channels = 0;
    std::string_view json;
    std::size_t data_at = 0, data_bytes = 0;
};

bool refuse(std::string& error, const char* why) {
    error = why;
    return false;
}

bool read_fmt(std::string_view body, Container& c, std::string& error) {
    if (body.size() < 16) return refuse(error, "the kit file is damaged (its format is cut short)");
    c.channels = get16(body, 2);
    const bool float32 = get16(body, 0) == kFloatFormat && get16(body, 14) == 32;
    if (!float32 || get32(body, 4) != kKitRate || c.channels < 1 || c.channels > kMaxChannels ||
        get16(body, 12) != 4 * c.channels) {
        return refuse(error, "the kit's audio is not 48 kHz float, mono or stereo");
    }
    c.have_fmt = true;
    return true;
}

// Walks the chunks of a file of `file_bytes`, of which `b` holds the first
// part. Stops, without an error, at a chunk that part does not hold.
bool walk(std::string_view b, std::uint64_t file_bytes, Container& c, std::string& error) {
    if (b.size() < 12 || b.substr(0, 4) != "RIFF" || b.substr(8, 4) != "WAVE") {
        return refuse(error, "this is not a kit file");
    }
    if (std::uint64_t{get32(b, 4)} + 8 != file_bytes) return refuse(error, "the kit file is cut short or damaged");
    std::uint64_t at = 12;
    while (at < file_bytes) {
        if (file_bytes - at < 8) return refuse(error, "the kit file is cut short or damaged");
        if (at + 8 > b.size()) return true;
        const std::string_view id = b.substr(static_cast<std::size_t>(at), 4);
        const std::uint64_t size = get32(b, static_cast<std::size_t>(at) + 4);
        const std::uint64_t body = at + 8;
        if (size > file_bytes - body) return refuse(error, "the kit file is cut short or damaged");
        const bool here = body + size <= b.size();
        const std::string_view bytes =
            here ? b.substr(static_cast<std::size_t>(body), static_cast<std::size_t>(size)) : std::string_view();
        if (id == "fmt ") {
            if (c.have_fmt) return refuse(error, "the kit file is damaged (two formats)");
            if (!here) return true;
            if (!read_fmt(bytes, c, error)) return false;
        } else if (id == "askt") {
            if (c.have_json) return refuse(error, "the kit file is damaged (two descriptions)");
            if (size > kMaxKitJsonBytes) return refuse(error, "the kit's description is too large");
            if (!here) return true;
            c.json = bytes;
            c.have_json = true;
        } else if (id == "data") {
            if (c.have_data) return refuse(error, "the kit file is damaged (two audio parts)");
            c.data_at = static_cast<std::size_t>(body);
            c.data_bytes = static_cast<std::size_t>(size);
            c.have_data = true;
        }
        at = body + size + (size & 1);
    }
    return true;
}

bool describe(const Container& c, DrumKit& kit, std::vector<std::size_t>& frames, std::string& error) {
    if (!c.have_json) return refuse(error, "this is an audio file, not a kit: it has no kit description");
    if (!c.have_fmt || !c.have_data) return refuse(error, "the kit file has no audio");
    kit.channels = c.channels;
    if (!kit_from_json(c.json, kit, frames, error)) return false;
    // At most kMaxSamples of kMaxSampleFrames each: no overflow.
    std::size_t total = 0;
    for (std::size_t n : frames) total += n;
    if (total * c.channels * 4 != c.data_bytes) {
        return refuse(error, "the kit's audio and its description do not agree");
    }
    return true;
}

bool read_bytes(const std::string& path, std::size_t max_read, std::string& out, std::uint64_t& file_bytes,
                std::string& error) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return refuse(error, "the kit file is not there");
    file_bytes = fs::file_size(path, ec);
    if (ec) return refuse(error, "the kit file cannot be read");
    if (file_bytes > kMaxKitBytes) return refuse(error, "the kit file is larger than 64 MB");
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) {
        error = std::string("the kit file cannot be opened: ") + std::strerror(errno);
        return false;
    }
    out.assign(static_cast<std::size_t>(std::min<std::uint64_t>(file_bytes, max_read)), '\0');
    const std::size_t got = out.empty() ? 0 : std::fread(&out[0], 1, out.size(), f);
    std::fclose(f);
    if (got != out.size()) return refuse(error, "the kit file cannot be read to its end");
    return true;
}

}  // namespace

bool encode_kit(const DrumKit& kit, std::string& bytes, std::string& error) {
    if (!check_kit(kit, error)) return false;
    std::string text;
    if (!kit_to_json(kit, text, error)) return false;
    if ((text.size() & 1) != 0) text.push_back('\n');
    if (text.size() > kMaxKitJsonBytes) return refuse(error, "the kit's description is too large");
    std::size_t values = 0;
    for (const Sample& s : kit.samples) values += s.audio.size();
    const std::size_t data = values * 4;
    // RIFF header, "WAVE", then fmt (16), fact (4), askt and data.
    const std::size_t total = 12 + (8 + 16) + (8 + 4) + (8 + text.size()) + (8 + data);
    if (total > kMaxKitBytes) return refuse(error, "the kit is larger than 64 MB");

    bytes.clear();
    bytes.reserve(total);
    bytes += "RIFF";
    put32(bytes, static_cast<std::uint32_t>(total - 8));
    bytes += "WAVEfmt ";
    put32(bytes, 16);
    put16(bytes, kFloatFormat);
    put16(bytes, kit.channels);
    put32(bytes, kKitRate);
    put32(bytes, kKitRate * kit.channels * 4);
    put16(bytes, kit.channels * 4);
    put16(bytes, 32);
    bytes += "fact";  // required beside a float format
    put32(bytes, 4);
    put32(bytes, static_cast<std::uint32_t>(values / kit.channels));
    bytes += "askt";
    put32(bytes, static_cast<std::uint32_t>(text.size()));
    bytes += text;
    bytes += "data";
    put32(bytes, static_cast<std::uint32_t>(data));
    for (const Sample& s : kit.samples) {
        for (float v : s.audio) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &v, 4);
            put32(bytes, bits);
        }
    }
    return true;
}

bool decode_kit(const std::string& bytes, DrumKit& kit, std::string& error) {
    if (bytes.size() > kMaxKitBytes) return refuse(error, "the kit file is larger than 64 MB");
    Container c;
    if (!walk(bytes, bytes.size(), c, error)) return false;
    DrumKit out;
    std::vector<std::size_t> frames;
    if (!describe(c, out, frames, error)) return false;
    std::size_t at = c.data_at;
    for (std::size_t i = 0; i < out.samples.size(); ++i) {
        std::vector<float>& audio = out.samples[i].audio;
        audio.resize(frames[i] * out.channels);
        for (float& v : audio) {
            const std::uint32_t bits = get32(bytes, at);
            std::memcpy(&v, &bits, 4);
            at += 4;
        }
    }
    if (!check_kit(out, error)) return false;
    kit = std::move(out);
    return true;
}

bool read_kit(const std::string& path, DrumKit& kit, std::string& error) {
    std::string bytes;
    std::uint64_t size = 0;
    return read_bytes(path, kMaxKitBytes, bytes, size, error) && decode_kit(bytes, kit, error);
}

bool read_kit_info(const std::string& path, KitInfo& info, std::string& error) {
    std::string head;
    std::uint64_t size = 0;
    if (!read_bytes(path, kHeadBytes, head, size, error)) return false;
    Container c;
    if (!walk(head, size, c, error)) return false;
    // An editor that saved the file may have moved the description behind
    // the audio.
    if (!(c.have_fmt && c.have_json && c.have_data) && size > head.size()) {
        c = Container();
        if (!read_bytes(path, kMaxKitBytes, head, size, error) || !walk(head, size, c, error)) return false;
    }
    DrumKit kit;
    std::vector<std::size_t> frames;
    if (!describe(c, kit, frames, error)) return false;
    info = kit_info(kit);
    return true;
}

bool write_kit(const std::string& path, const DrumKit& kit, std::string& error) {
    std::string bytes;
    if (!encode_kit(kit, bytes, error)) return false;
    const fs::path target(path);
    const fs::path folder = target.parent_path();
    std::error_code ec;
    if (!folder.empty()) fs::create_directories(folder, ec);
    if (ec) {
        error = "the kit folder cannot be made: " + ec.message();
        return false;
    }
    // A temporary left by a killed writer is ours to replace.
    const std::string tmp = (folder / ("." + target.filename().string() + ".tmp")).string();
    fs::remove(tmp, ec);
    std::FILE* f = platform::create_exclusive(tmp);
    if (f == nullptr) {
        error = std::string("the kit cannot be written: ") + std::strerror(errno);
        return false;
    }
    const bool wrote = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    // A platform with no sync (ENOSYS) claims no durability; the kit is
    // still written.
    const bool synced = wrote && (platform::sync_data(f) || errno == ENOSYS);
    const bool closed = std::fclose(f) == 0;
    if (!synced || !closed) {
        fs::remove(tmp, ec);
        return refuse(error, "the kit cannot be written: is the disk full?");
    }
    fs::rename(tmp, target, ec);
    if (ec) {
        error = "the kit cannot be written: " + ec.message();
        fs::remove(tmp, ec);
        return false;
    }
    // The kit is in place whatever this says; it only matters on a power cut.
    if (!folder.empty()) (void)platform::sync_directory(folder.string());
    return true;
}

}  // namespace sonora::drumkit
