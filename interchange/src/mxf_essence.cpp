// SPDX-License-Identifier: GPL-3.0-or-later
#include "mxf_essence.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

#include "sonora/wav_writer.h"

namespace sonora::interchange {

namespace {

struct Descriptor {
    bool found = false;
    uint32_t channels = 0;
    uint32_t bits = 0;
    uint32_t block_align = 0;
    uint32_t rate = 0;
    bool compressed = false;
};

struct File {
    std::ifstream f;
    uint64_t size = 0;
};

uint64_t be(const uint8_t* p, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; ++i) v = (v << 8) | p[i];
    return v;
}

// The offset is carried as a 64-bit streamoff end to end: a 32-bit offset
// wraps past 2 GiB on Windows and 32-bit builds.
bool read_at(std::istream& f, uint64_t pos, void* dst, size_t n) {
    if (pos > static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max())) return false;
    f.clear();
    f.seekg(static_cast<std::streamoff>(pos));
    if (!f) return false;
    f.read(static_cast<char*>(dst), static_cast<std::streamsize>(n));
    return static_cast<size_t>(f.gcount()) == n;
}

// BER length at `pos`; `used` is the bytes it took.
bool read_ber(File& file, uint64_t pos, uint64_t& len, unsigned& used) {
    uint8_t b[9];
    if (pos >= file.size || !read_at(file.f, pos, b, 1)) return false;
    if (!(b[0] & 0x80)) {
        len = b[0];
        used = 1;
        return true;
    }
    const unsigned n = b[0] & 0x7f;
    if (n == 0 || n > 8 || pos + 1 + n > file.size || !read_at(file.f, pos + 1, b, n)) return false;
    len = be(b, static_cast<int>(n));
    used = 1 + n;
    return true;
}

// Key prefix of a sound descriptor set: 06.0E.2B.34.02.53.01.01.0D.01.01.01.01.01.<kind>.00
bool is_sound_descriptor(const uint8_t* k) {
    static const uint8_t pre[] = {0x06, 0x0E, 0x2B, 0x34, 0x02, 0x53, 0x01, 0x01,
                                  0x0D, 0x01, 0x01, 0x01, 0x01, 0x01};
    for (size_t i = 0; i < sizeof pre; ++i)
        if (k[i] != pre[i]) return false;
    return k[14] == 0x42 || k[14] == 0x43 || k[14] == 0x47 || k[14] == 0x48;
}

// 06.0E.2B.34.01.02.01.01.0D.01.03.01.16.*; byte 7 is the registry version.
bool is_sound_element(const uint8_t* k) {
    static const uint8_t pre[] = {0x06, 0x0E, 0x2B, 0x34, 0x01, 0x02, 0x01};
    for (size_t i = 0; i < sizeof pre; ++i)
        if (k[i] != pre[i]) return false;
    return k[8] == 0x0D && k[9] == 0x01 && k[10] == 0x03 && k[11] == 0x01 &&
           k[12] == 0x16;
}

// The local set: 2-byte tag, 2-byte length, value. The standard tags are
// static, so the primer pack is not needed for these.
bool parse_descriptor(const std::vector<uint8_t>& v, Descriptor& d, std::string& error) {
    size_t i = 0;
    while (i + 4 <= v.size()) {
        const unsigned tag = static_cast<unsigned>(be(&v[i], 2));
        const size_t len = static_cast<size_t>(be(&v[i + 2], 2));
        i += 4;
        if (len > v.size() - i) {
            error = "MXF: descriptor property runs past its set";
            return false;
        }
        const uint8_t* p = &v[i];
        if (tag == 0x3D07 && len == 4) d.channels = static_cast<uint32_t>(be(p, 4));
        else if (tag == 0x3D01 && len == 4) d.bits = static_cast<uint32_t>(be(p, 4));
        else if (tag == 0x3D0A && len == 2) d.block_align = static_cast<uint32_t>(be(p, 2));
        else if (tag == 0x3D03 && len == 8) {
            const uint64_t num = be(p, 4), den = be(p + 4, 4);
            d.rate = (den == 0 || num % den != 0 || num / den > 0xFFFFFFFFu)
                         ? 0
                         : static_cast<uint32_t>(num / den);
        } else if (tag == 0x3D06 && len == 16) {
            // Sound coding UL 06.0E.2B.34.04.01.01.xx.04.02.02.01.*: uncompressed.
            static const uint8_t pcm[] = {0x04, 0x02, 0x02, 0x01};
            for (int k = 0; k < 4; ++k)
                if (p[8 + k] != pcm[k]) d.compressed = true;
        }
        i += len;
    }
    d.found = true;
    return true;
}

bool check_descriptor(const Descriptor& d, std::string& error) {
    if (d.compressed) {
        error = "MXF: compressed audio essence is not supported (PCM only)";
    } else if (d.channels == 0 || d.channels > 64) {
        error = "MXF: descriptor channel count is " + std::to_string(d.channels);
    } else if (d.bits != 16 && d.bits != 24 && d.bits != 32) {
        error = "MXF: " + std::to_string(d.bits) + "-bit audio is not supported (16, 24, 32)";
    } else if (d.rate < 8000 || d.rate > 768000) {
        error = "MXF: descriptor sample rate is missing or invalid";
    } else if (d.block_align != 0 && d.block_align != d.channels * d.bits / 8) {
        error = "MXF: block layout is not plain interleaved PCM";
    } else {
        return true;
    }
    return false;
}

float decode(const uint8_t* p, uint32_t bits) {
    if (bits == 16) {
        const int16_t s = static_cast<int16_t>(p[0] | (p[1] << 8));
        return static_cast<float>(s) / 32768.0f;
    }
    if (bits == 24) {
        int32_t s = p[0] | (p[1] << 8) | (p[2] << 16);
        if (s & 0x800000) s -= 0x1000000;
        return static_cast<float>(s) / 8388608.0f;
    }
    const uint32_t u = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                       (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
    return static_cast<float>(static_cast<double>(static_cast<int32_t>(u)) / 2147483648.0);
}

// Streams one essence element through the writer in bounded chunks.
bool write_element(File& file, uint64_t pos, uint64_t len, const Descriptor& d, WavWriter& w,
                   uint64_t& frames, std::string& error) {
    const uint32_t frame_bytes = d.channels * d.bits / 8;
    if (len % frame_bytes != 0) {
        error = "MXF: essence element is not a whole number of frames";
        return false;
    }
    const size_t chunk_frames = 4096;
    std::vector<uint8_t> raw(chunk_frames * frame_bytes);
    std::vector<float> out(chunk_frames * d.channels);
    uint64_t left = len / frame_bytes;
    while (left > 0) {
        const size_t n = static_cast<size_t>(left < chunk_frames ? left : chunk_frames);
        if (!read_at(file.f, pos, raw.data(), n * frame_bytes)) {
            error = "MXF: file ends inside the essence";
            return false;
        }
        for (size_t i = 0; i < n * d.channels; ++i) out[i] = decode(&raw[i * d.bits / 8], d.bits);
        if (!w.write(out.data(), n)) {
            error = "MXF: cannot write the WAV: " + w.failure();
            return false;
        }
        pos += n * frame_bytes;
        left -= n;
        frames += n;
    }
    return true;
}

bool convert(File& file, const std::string& wav, std::string& error) {
    Descriptor d;
    WavWriter w;
    uint64_t frames = 0, pos = 0;
    while (pos < file.size) {
        uint8_t key[16];
        uint64_t len = 0;
        unsigned used = 0;
        if (file.size - pos < 17 || !read_at(file.f, pos, key, 16) ||
            !read_ber(file, pos + 16, len, used)) {
            error = "MXF: truncated KLV header";
            return false;
        }
        const uint64_t body = pos + 16 + used;
        if (len > file.size - body) {
            error = "MXF: a KLV length runs past the end of the file";
            return false;
        }
        if (is_sound_descriptor(key) && !d.found) {
            std::vector<uint8_t> v(static_cast<size_t>(len));
            if (len > (1u << 20) || (len && !read_at(file.f, body, v.data(), v.size()))) {
                error = "MXF: unreadable sound descriptor";
                return false;
            }
            if (!parse_descriptor(v, d, error) || !check_descriptor(d, error)) return false;
        } else if (is_sound_element(key)) {
            if (!d.found) {
                error = "MXF: sound essence before any sound descriptor";
                return false;
            }
            if (!w.is_open() &&
                !w.open(wav, d.rate, static_cast<uint16_t>(d.channels),
                        d.bits == 32 ? WavWriter::Format::Float32 : WavWriter::Format::Int24, 0)) {
                error = "MXF: cannot create " + wav;
                return false;
            }
            if (!write_element(file, body, len, d, w, frames, error)) return false;
        }
        pos = body + len;
    }
    if (!d.found) {
        error = "MXF: no sound descriptor (not PCM audio, or not an MXF file)";
        return false;
    }
    if (frames == 0) {
        error = "MXF: no sound essence";
        return false;
    }
    if (!w.close()) {
        error = "MXF: cannot finish the WAV";
        return false;
    }
    return true;
}

}  // namespace

bool mxf_to_wav(const std::string& mxf, const std::string& wav, std::string& error) {
    error.clear();
    std::error_code exists;
    if (std::filesystem::exists(wav, exists)) {
        error = "MXF: " + wav + " already exists";
        return false;
    }
    File file;
    try {
        file.f.open(mxf, std::ios::binary);
        if (!file.f.is_open()) {
            error = "MXF: cannot open " + mxf;
            return false;
        }
        file.f.seekg(0, std::ios::end);
        const std::streamoff end = file.f.tellg();
        file.size = end < 0 ? 0 : static_cast<uint64_t>(end);
        if (convert(file, wav, error)) return true;
    } catch (...) {
        error = "MXF: out of memory reading " + mxf;
    }
    std::error_code ec;
    std::filesystem::remove(wav, ec);
    return false;
}

}  // namespace sonora::interchange
