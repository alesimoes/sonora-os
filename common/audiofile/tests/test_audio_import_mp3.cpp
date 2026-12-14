// SPDX-License-Identifier: GPL-3.0-or-later
//
// MP3 through the decoding seam (ADR-0378). Everywhere: random bytes, an
// empty file and a missing file are refused with a reason and leave no
// destination; a WAV named .mp3 still imports, because the bytes decide. With
// LAME in the build: a chirp encoded with a LAME tag imports back with the
// source's exact length and zero lag (encoder delay and padding removed), a
// seek reads the same samples as a straight read, a truncated copy is
// refused, and a conversion to 48 kHz keeps the length.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "sonora/audio_file_reader.h"
#include "sonora/audio_import.h"
#include "sonora/wav_reader.h"
#include "sonora/wav_writer.h"

#ifdef SONORA_HAVE_LAME
#include <lame.h>
#endif

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            return 1;                                                                \
        }                                                                            \
    } while (0)

namespace {

using namespace sonora;
constexpr double kPi = 3.14159265358979323846;

bool exists(const std::string& p) {
    std::FILE* f = std::fopen(p.c_str(), "rb");
    if (f) std::fclose(f);
    return f != nullptr;
}

bool write_bytes(const std::string& p, const std::vector<unsigned char>& b) {
    std::FILE* f = std::fopen(p.c_str(), "wb");
    if (!f) return false;
    const bool ok = b.empty() || std::fwrite(b.data(), 1, b.size(), f) == b.size();
    return std::fclose(f) == 0 && ok;
}

// A rising chirp: its autocorrelation has one sharp peak, so a lag of even
// one sample shows.
std::vector<float> chirp(int64_t frames, uint32_t rate) {
    std::vector<float> s(static_cast<std::size_t>(frames));
    const double f0 = 200.0, f1 = 5000.0, t1 = double(frames) / rate;
    for (int64_t i = 0; i < frames; ++i) {
        const double t = double(i) / rate;
        const double phase = 2 * kPi * (f0 * t + (f1 - f0) * t * t / (2 * t1));
        s[static_cast<std::size_t>(i)] = static_cast<float>(0.3 * std::sin(phase));
    }
    return s;
}

int refusals() {
    const std::string dst = "test_audio_import_mp3_refused.wav";
    std::remove(dst.c_str());

    std::vector<unsigned char> junk(65536);
    uint32_t x = 12345;
    for (unsigned char& b : junk) {
        x = x * 1664525u + 1013904223u;
        b = static_cast<unsigned char>(x >> 24);
    }
    const std::string garbage = "test_audio_import_mp3_garbage.mp3";
    CHECK(write_bytes(garbage, junk));
    const std::string empty = "test_audio_import_mp3_empty.mp3";
    CHECK(write_bytes(empty, {}));

    for (const std::string& src : {garbage, empty, std::string("test_audio_import_mp3_missing.mp3")}) {
        ImportResult r;
        std::string why;
        CHECK(!import_audio(src, dst, 48000, nullptr, nullptr, r, why));
        CHECK(!why.empty());
        CHECK(!exists(dst));
        AudioInfo info;
        CHECK(!probe_audio(src, info, why));
        CHECK(!why.empty());
    }

    // A WAV under an MP3 name: the bytes decide, not the name.
    const std::string named = "test_audio_import_mp3_is_wav.mp3";
    std::remove(named.c_str());
    {
        WavWriter w;
        CHECK(w.open(named, 48000, 1, WavWriter::Format::Float32, 0));
        const std::vector<float> s = chirp(4800, 48000);
        CHECK(w.write(s.data(), s.size()));
        CHECK(w.close());
    }
    AudioFileReader rd;
    std::string why;
    CHECK(rd.open(named, why));
    CHECK(rd.kind() == AudioFileReader::Kind::Wav);
    CHECK(rd.frames() == 4800);

    CHECK(readable_audio_extension("MP3"));
    CHECK(readable_audio_extension("wav"));
    CHECK(!readable_audio_extension("flac"));

    std::remove(garbage.c_str());
    std::remove(empty.c_str());
    std::remove(named.c_str());
    return 0;
}

#ifdef SONORA_HAVE_LAME

// What the LAME command line does: encode with the tag frame reserved, then
// write the finished LAME tag (delay, padding, frame count) over it.
bool encode_tagged(const std::vector<float>& mono, uint32_t rate, int channels, std::vector<unsigned char>& out) {
    lame_t gf = lame_init();
    if (!gf) return false;
    lame_set_in_samplerate(gf, static_cast<int>(rate));
    lame_set_out_samplerate(gf, static_cast<int>(rate));
    lame_set_num_channels(gf, channels);
    lame_set_mode(gf, channels == 1 ? MONO : JOINT_STEREO);
    lame_set_VBR(gf, vbr_off);
    lame_set_brate(gf, 320);
    lame_set_bWriteVbrTag(gf, 1);
    bool ok = lame_init_params(gf) >= 0;
    out.assign(mono.size() * 5 / 4 + 7200 + 16384, 0);
    int used = 0;
    if (ok) {
        const int n = lame_encode_buffer_ieee_float(gf, mono.data(), mono.data(), static_cast<int>(mono.size()),
                                                    out.data(), static_cast<int>(out.size()));
        ok = n >= 0;
        used = ok ? n : 0;
    }
    if (ok) {
        const int n = lame_encode_flush(gf, out.data() + used, static_cast<int>(out.size()) - used);
        ok = n >= 0;
        used += ok ? n : 0;
    }
    if (ok) {
        unsigned char tag[4096];
        const std::size_t t = lame_get_lametag_frame(gf, tag, sizeof tag);
        ok = t > 0 && t <= static_cast<std::size_t>(used);
        if (ok) std::memcpy(out.data(), tag, t);
    }
    lame_close(gf);
    out.resize(static_cast<std::size_t>(used));
    return ok;
}

// The lag within +-1200 frames (more than LAME's whole delay) where the
// decode best matches the source, and the normalised correlation there.
int best_lag(const std::vector<float>& src, const std::vector<float>& dec, double& corr) {
    const int64_t n = static_cast<int64_t>(std::min(src.size(), dec.size()));
    int best = 0;
    double best_c = -2.0;
    for (int lag = -1200; lag <= 1200; ++lag) {
        double sxy = 0, sxx = 0, syy = 0;
        for (int64_t i = 2000; i < n - 2000; i += 3) {
            const double a = src[static_cast<std::size_t>(i)];
            const double b = dec[static_cast<std::size_t>(i + lag)];
            sxy += a * b;
            sxx += a * a;
            syy += b * b;
        }
        const double c = sxy / std::sqrt(sxx * syy + 1e-30);
        if (c > best_c) {
            best_c = c;
            best = lag;
        }
    }
    corr = best_c;
    return best;
}

int round_trip(int channels) {
    constexpr uint32_t kRate = 44100;
    constexpr int64_t kFrames = 2 * 44100 + 123;  // not a whole number of MP3 frames
    const std::vector<float> src = chirp(kFrames, kRate);
    std::vector<unsigned char> mp3;
    CHECK(encode_tagged(src, kRate, channels, mp3));
    const std::string path = "test_audio_import_mp3_rt" + std::to_string(channels) + ".mp3";
    CHECK(write_bytes(path, mp3));

    AudioInfo info;
    std::string why;
    CHECK(probe_audio(path, info, why));
    CHECK(info.mp3);
    CHECK(info.channels == channels);
    CHECK(info.sample_rate == kRate);
    CHECK(info.frames == kFrames);

    const std::string dst = "test_audio_import_mp3_rt_dst.wav";
    std::remove(dst.c_str());
    ImportResult r;
    std::atomic<int> progress{0};
    CHECK(import_audio(path, dst, kRate, &progress, nullptr, r, why));
    CHECK(r.frames == kFrames);
    CHECK(r.floating);
    CHECK(!r.resampled);
    CHECK(progress.load() == 1000);

    WavReader w;
    CHECK(w.open(dst, why));
    CHECK(w.frames() == kFrames);
    CHECK(w.encoding() == WavReader::Encoding::Float32);
    std::vector<float> il(static_cast<std::size_t>(kFrames) * channels);
    CHECK(w.read(0, kFrames, il.data()) == kFrames);
    std::vector<float> dec(static_cast<std::size_t>(kFrames));
    for (int64_t i = 0; i < kFrames; ++i) dec[static_cast<std::size_t>(i)] = il[static_cast<std::size_t>(i) * channels];
    double corr = 0;
    const int lag = best_lag(src, dec, corr);
    std::printf("mp3 round trip, %d ch: lag %d, correlation %.5f\n", channels, lag, corr);
    CHECK(lag == 0);
    CHECK(corr > 0.99);

    // A seek into the middle reads what a straight read put there.
    AudioFileReader rd;
    CHECK(rd.open(path, why));
    std::vector<float> part(static_cast<std::size_t>(1000) * channels);
    CHECK(rd.read(50000, 1000, part.data()) == 1000);
    std::vector<float> straight(static_cast<std::size_t>(kFrames) * channels);
    CHECK(rd.read(0, kFrames, straight.data()) == kFrames);
    for (std::size_t i = 0; i < part.size(); ++i) {
        CHECK(std::fabs(part[i] - straight[static_cast<std::size_t>(50000) * channels + i]) < 1e-6f);
    }

    // Converted to 48 kHz on the way in, the length scales and nothing is lost.
    std::remove(dst.c_str());
    CHECK(import_audio(path, dst, 48000, nullptr, nullptr, r, why));
    CHECK(r.resampled);
    CHECK(r.frames == static_cast<int64_t>(std::llround(double(kFrames) * 48000.0 / kRate)));

    // An interrupted download: the tag promises frames the file lacks.
    std::remove(dst.c_str());
    const std::string cut = "test_audio_import_mp3_cut.mp3";
    CHECK(write_bytes(cut, std::vector<unsigned char>(mp3.begin(), mp3.begin() + mp3.size() * 6 / 10)));
    CHECK(!import_audio(cut, dst, kRate, nullptr, nullptr, r, why));
    CHECK(why.find("truncated") != std::string::npos);
    CHECK(!exists(dst));

    std::remove(path.c_str());
    std::remove(cut.c_str());
    return 0;
}

#endif

}  // namespace

int main() {
    if (refusals() != 0) return 1;
#ifdef SONORA_HAVE_LAME
    if (round_trip(2) != 0) return 1;
    if (round_trip(1) != 0) return 1;
#else
    std::printf("LAME not in this build: the round trip is skipped\n");
#endif
    std::printf("audio_import_mp3 ok\n");
    return 0;
}
