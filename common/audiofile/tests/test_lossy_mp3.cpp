// SPDX-License-Identifier: GPL-3.0-or-later
//
// MP3 export over LAME (ADR-0263): a 1 kHz tone goes through export_lossy at
// CBR 320/256/192 and VBR V0/V2. The file is walked frame by frame by a
// header parser written here from the published MPEG-1 Layer III layout, then
// decoded with LAME's decoder (hip) for length and level. Requests MP3 cannot
// take are refused by name and leave no file.
#include <lame.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "sonora/lossy_export.h"
#include "sonora/wav_writer.h"

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            return 1;                                                              \
        }                                                                          \
    } while (0)

namespace {

using namespace sonora;

constexpr double kPi = 3.14159265358979323846;
constexpr double kAmp = 0.3;
constexpr int kFrames = 44100;  // one second
constexpr std::size_t kSamplesPerFrame = 1152;
// LAME's encoder delay (576 + 529) plus the flush's padding to whole frames.
constexpr std::size_t kMaxExtra = 3 * kSamplesPerFrame;

bool make_source(const std::string& path, uint32_t rate) {
    std::remove(path.c_str());
    WavWriter w;
    if (!w.open(path, rate, 2, WavWriter::Format::Float32, 0)) return false;
    std::vector<float> il(static_cast<std::size_t>(kFrames) * 2);
    for (int i = 0; i < kFrames; ++i) {
        const float s = static_cast<float>(kAmp * std::sin(2 * kPi * 1000.0 * i / rate));
        il[2 * i] = s;
        il[2 * i + 1] = s;
    }
    return w.write(il.data(), static_cast<std::size_t>(kFrames)) && w.close();
}

std::vector<unsigned char> slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<unsigned char>(std::istreambuf_iterator<char>(f),
                                      std::istreambuf_iterator<char>());
}

bool exists(const std::string& path) { return std::ifstream(path, std::ios::binary).good(); }

struct Walk {
    std::size_t frames = 0;
    uint32_t min_kbps = 0;
    uint32_t max_kbps = 0;
    bool ok = false;
};

// Every byte of the file must belong to an MPEG-1 Layer III frame at 44.1 kHz.
Walk walk_frames(const std::vector<unsigned char>& b) {
    static const uint32_t kbps[16] = {0,   32,  40,  48,  56,  64,  80,  96,
                                      112, 128, 160, 192, 224, 256, 320, 0};
    Walk w;
    std::size_t i = 0;
    while (i + 4 <= b.size()) {
        const bool sync = b[i] == 0xFF && (b[i + 1] & 0xE0) == 0xE0;
        const bool mpeg1_l3 = ((b[i + 1] >> 3) & 3) == 3 && ((b[i + 1] >> 1) & 3) == 1;
        const uint32_t rate_kbps = kbps[b[i + 2] >> 4];
        const bool at_44k1 = ((b[i + 2] >> 2) & 3) == 0;
        if (!sync || !mpeg1_l3 || rate_kbps == 0 || !at_44k1) return w;
        const std::size_t len = 144 * rate_kbps * 1000 / 44100 + ((b[i + 2] >> 1) & 1);
        w.min_kbps = w.frames == 0 || rate_kbps < w.min_kbps ? rate_kbps : w.min_kbps;
        w.max_kbps = rate_kbps > w.max_kbps ? rate_kbps : w.max_kbps;
        ++w.frames;
        i += len;
    }
    w.ok = i == b.size() && w.frames > 0;
    return w;
}

// Left channel decoded by LAME's hip decoder. hip_decode1 hands back at most
// one frame per call and may return 0 for "need more data" (LAME 3.100 does
// after the first frame), so feed one MP3 frame at a time and drain what
// hip holds before the next; a 0 never ends the decode early.
std::vector<short> decode_left(const std::vector<unsigned char>& b) {
    hip_t hip = hip_decode_init();
    std::vector<short> out;
    std::vector<short> l(kSamplesPerFrame), r(kSamplesPerFrame);
    std::vector<unsigned char> in(b);
    std::size_t i = 0;
    while (i + 4 <= in.size()) {
        static const uint32_t kbps[16] = {0,   32,  40,  48,  56,  64,  80,  96,
                                          112, 128, 160, 192, 224, 256, 320, 0};
        const std::size_t len =
            144 * kbps[in[i + 2] >> 4] * 1000 / 44100 + ((in[i + 2] >> 1) & 1);
        if (len == 0 || i + len > in.size()) break;
        int n = hip_decode1(hip, in.data() + i, len, l.data(), r.data());
        while (n > 0) {
            out.insert(out.end(), l.begin(), l.begin() + n);
            n = hip_decode1(hip, in.data(), 0, l.data(), r.data());
        }
        i += len;
    }
    hip_decode_exit(hip);
    return out;
}

bool near_level(const std::vector<short>& pcm) {
    double sum = 0;
    const std::size_t a = pcm.size() / 4, z = pcm.size() * 3 / 4;
    for (std::size_t i = a; i < z; ++i) sum += (pcm[i] / 32768.0) * (pcm[i] / 32768.0);
    const double rms = std::sqrt(sum / static_cast<double>(z - a));
    const double want = kAmp / std::sqrt(2.0);
    return std::fabs(rms - want) < 0.1 * want;
}

int encodes(const LossyRegistry& reg, const std::string& src, uint32_t kbps, int vbr) {
    const std::string dst = "lossy_mp3_out.mp3";
    std::string error;
    if (!export_lossy(src, dst, LossyCodec::Mp3, kbps * 1000, ExportMeta{}, 0.0, reg, error, vbr)) {
        std::fprintf(stderr, "mp3 %u kb/s vbr %d: %s\n", kbps, vbr, error.c_str());
        return 1;
    }
    const std::vector<unsigned char> bytes = slurp(dst);
    const Walk w = walk_frames(bytes);
    CHECK(w.ok);
    if (vbr == kLossyCbr) {
        CHECK(w.min_kbps == kbps && w.max_kbps == kbps);
    } else {
        CHECK(w.min_kbps != w.max_kbps);  // a VBR file really varies
    }
    const std::vector<short> pcm = decode_left(bytes);
    if (pcm.size() != w.frames * kSamplesPerFrame)
        std::fprintf(stderr, "decoded %zu samples from %zu frames\n", pcm.size(), w.frames);
    CHECK(pcm.size() == w.frames * kSamplesPerFrame);
    CHECK(pcm.size() >= static_cast<std::size_t>(kFrames));
    CHECK(pcm.size() <= static_cast<std::size_t>(kFrames) + kMaxExtra);
    CHECK(near_level(pcm));
    std::printf("mp3 %s%u: %zu frames, %zu bytes, %u-%u kb/s\n", vbr == kLossyCbr ? "cbr " : "V",
                vbr == kLossyCbr ? kbps : static_cast<uint32_t>(vbr), w.frames, bytes.size(),
                w.min_kbps, w.max_kbps);
    std::remove(dst.c_str());
    return 0;
}

int refuses(const LossyRegistry& reg, const std::string& src, uint32_t kbps, int vbr,
            const std::string& names) {
    const std::string dst = "lossy_mp3_refused.mp3";
    std::remove(dst.c_str());
    std::string error;
    CHECK(!export_lossy(src, dst, LossyCodec::Mp3, kbps * 1000, ExportMeta{}, 0.0, reg, error, vbr));
    CHECK(error.find("MP3") != std::string::npos);
    CHECK(error.find(names) != std::string::npos);
    CHECK(!exists(dst));
    return 0;
}

}  // namespace

int main() {
    LossyRegistry reg;
    std::string error;
    CHECK(register_builtin_lossy_codecs(reg, error));
    CHECK(reg.available(LossyCodec::Mp3));
    const std::string src = "lossy_mp3_src.wav";
    CHECK(make_source(src, 44100));
    for (uint32_t kbps : {320u, 256u, 192u}) {
        if (encodes(reg, src, kbps, kLossyCbr) != 0) return 1;
    }
    for (int q : {0, 2}) {
        if (encodes(reg, src, 320, q) != 0) return 1;
    }
    if (refuses(reg, src, 128, kLossyCbr, "128 kb/s") != 0) return 1;
    if (refuses(reg, src, 320, 5, "V5") != 0) return 1;
    const std::string hi = "lossy_mp3_src96k.wav";
    CHECK(make_source(hi, 96000));
    if (refuses(reg, hi, 320, kLossyCbr, "96000 Hz") != 0) return 1;
    std::remove(src.c_str());
    std::remove(hi.c_str());
    std::printf("lossy_mp3: ok\n");
    return 0;
}
