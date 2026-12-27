// SPDX-License-Identifier: GPL-3.0-or-later
//
// A recording as Tonal Trim's reference (tonaltrim_reference.h), measured:
//   1. pink noise read back from a WAV measures as pink: the level per bin
//      falls 3 dB per octave, and the 24-band shape the adaptive mode gets
//      from it is flat (Neutral is pink noise);
//   2. white noise measures 3 dB per octave above that, in both;
//   3. the bundles' slot offers the recordings beside the JSON target, takes
//      a WAV, and says why it refuses a recording that is too short, one in a
//      format nobody decodes, and a file that is not audio;
//   4. end to end: Match with a white-noise recording as its File target
//      brightens a pink input, as the same target written as JSON does
//      (test_match_wire);
//   5. the same measurement as a JSON file of 598 points steers the adaptive
//      mode too: before, more than 128 points was not an adaptive target and
//      the file did nothing there (audit 2026-12-27).
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "signals.h"
#include "sonora/measure/measure.h"
#include "sonora/native/tonaltrim.h"
#include "sonora/native/tonaltrim_reference.h"
#include "sonora/tonaltrim/bands.h"
#include "sonora/tonaltrim/target.h"

using namespace sonora::native;
using namespace sonora::native::tonaltrim_params;
namespace fs = std::filesystem;
namespace tt = sonora::tonaltrim;

namespace {

constexpr double kFs = 48000.0;
constexpr std::uint32_t kBlock = 256;
using Chans = std::vector<std::vector<float>>;

// Stereo noise at about -20 dBFS RMS: pink (Kellet's filter) or white.
Chans noise(double seconds, bool pink, std::uint64_t seed) {
    const auto n = static_cast<std::size_t>(seconds * kFs) / kBlock * kBlock;
    Chans x(2, std::vector<float>(n));
    for (std::size_t c = 0; c < 2; ++c) {
        tt_test::Pink p(seed + 17 * c);
        tt_test::Rng w(seed + 17 * c);
        double sum2 = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            x[c][i] = static_cast<float>(pink ? p.next() : w.white());
            sum2 += static_cast<double>(x[c][i]) * x[c][i];
        }
        const double k = 0.1 / std::sqrt(sum2 / static_cast<double>(n));
        for (float& v : x[c]) v = static_cast<float>(v * k);
    }
    return x;
}

std::string wav(const fs::path& dir, const char* name, const Chans& x) {
    const std::string path = (dir / name).string();
    if (!sonora::measure::write_wav_f32(path, x, kFs)) std::abort();
    return path;
}

// The measured level at the grid point nearest `f`.
double at(const std::vector<double>& hz, const std::vector<double>& db, double f) {
    const auto it = std::lower_bound(hz.begin(), hz.end(), f);
    return db[static_cast<std::size_t>(std::min<std::ptrdiff_t>(it - hz.begin(), static_cast<std::ptrdiff_t>(hz.size()) - 1))];
}

std::uint32_t band_nearest(double f) {
    const auto centres = tt::band_centres();
    std::uint32_t best = 0;
    for (std::uint32_t b = 1; b < tt::kBands; ++b)
        if (std::fabs(std::log(centres[b] / f)) < std::fabs(std::log(centres[best] / f))) best = b;
    return best;
}

int test_pink_and_white_measure_as_they_are(const std::string& pink_wav, const std::string& white_wav) {
    const auto centres = tt::band_centres();
    const std::uint32_t lo = band_nearest(300.0), hi = band_nearest(2400.0);
    for (const bool pink : {true, false}) {
        std::vector<double> hz, db;
        std::string err;
        CHECK(read_tonaltrim_reference(pink ? pink_wav : white_wav, hz, db, err));
        CHECK(hz.size() == db.size() && hz.size() > 500 && hz.front() < 81.0 && hz.back() > 5900.0);
        // The roles that reach further have something to match there.
        CHECK(hz.front() < 21.0 && hz.back() > 19000.0);
        for (std::size_t i = 1; i < hz.size(); ++i) CHECK(hz[i] > hz[i - 1]);
        // Per bin: pink falls 3 dB per octave, white is flat. 200 Hz to 3.2 kHz is four octaves.
        const double fall = at(hz, db, 200.0) - at(hz, db, 3200.0);
        std::printf("%s noise as a recording: 200 Hz over 3.2 kHz, per bin, %.2f dB\n", pink ? "pink" : "white", fall);
        CHECK_LE(std::fabs(fall - (pink ? 12.04 : 0.0)), 1.5, "measured slope against the noise's own, dB");
        // The adaptive mode's shape is relative to pink noise.
        tt::TargetShape shape;
        CHECK(tt::target_from_spectrum(hz, db, {}, shape, err));
        const double rise = shape.db[hi] - shape.db[lo];
        const double want = pink ? 0.0 : 10.0 * std::log10(centres[hi] / centres[lo]);
        std::printf("%s noise as a recording: 24-band shape, %.0f Hz over %.0f Hz, %.2f dB (pink noise is 0)\n",
                    pink ? "pink" : "white", centres[hi], centres[lo], rise);
        CHECK_LE(std::fabs(rise - want), 1.5, "the 24-band shape's rise against the noise's own, dB");
        if (pink) {
            double least = 1e9, most = -1e9;
            for (std::uint32_t b = 0; b < tt::kBands; ++b) {
                if (centres[b] < 150.0 || centres[b] > 5000.0) continue;
                least = std::min(least, shape.db[b]);
                most = std::max(most, shape.db[b]);
            }
            CHECK_LE(most - least, 2.0, "pink noise's 24-band shape, spread over 150 Hz to 5 kHz, dB");
        }
    }
    return 0;
}

int test_slot_takes_recordings_and_says_why_not(const fs::path& dir, const std::string& pink_wav) {
    auto p = make_tonaltrim_plugin();
    const std::string ext = p->files()->slot(0).extensions;
    CHECK(ext.find("json") == 0 && ext.find("wav") != std::string::npos);
    // The neutral factory still offers the JSON target alone.
    CHECK(std::string(make_tonaltrim()->files()->slot(0).extensions) == "json");
    std::string err;
    CHECK(p->files()->load(0, pink_wav, err));
    CHECK(p->files()->path(0) == pink_wav && err.empty());
    // Too short to tell a timbre from the notes: refused, the slot keeps what it had.
    const std::string brief = wav(dir, "short.wav", noise(2.0, true, 5));
    CHECK(!p->files()->load(0, brief, err));
    CHECK(err.find("shorter than 10 s") != std::string::npos);
    CHECK(p->files()->path(0) == pink_wav);
    // A format common/audiofile does not decode is named, not "bad JSON".
    const std::string flac = (dir / "reference.flac").string();
    std::ofstream(flac, std::ios::binary) << "fLaC";
    CHECK(!p->files()->load(0, flac, err));
    CHECK(err.find(".flac") != std::string::npos && err.find("WAV") != std::string::npos);
    // Not audio at all, under an audio name.
    const std::string fake = (dir / "fake.wav").string();
    std::ofstream(fake, std::ios::binary) << "{\"bands_hz\": [1, 2]}";
    CHECK(!p->files()->load(0, fake, err) && !err.empty());
    CHECK(p->files()->path(0) == pink_wav);
    // Without a reader a recording is refused as it always was.
    CHECK(!make_tonaltrim()->files()->load(0, pink_wav, err) && !err.empty());
    CHECK(p->files()->load(0, "", err) && p->files()->path(0).empty());
    return 0;
}

Chans render(Processor& p, const Chans& x) {
    Chans y(2, std::vector<float>(x[0].size()));
    const Transport tr;
    for (std::size_t pos = 0; pos + kBlock <= x[0].size(); pos += kBlock) {
        const float* in[2] = {&x[0][pos], &x[1][pos]};
        float* out[2] = {&y[0][pos], &y[1][pos]};
        p.process(AudioBuffers{in, out, nullptr, 2, 0, kBlock}, nullptr, 0, tr);
    }
    return y;
}

double band_db(const std::vector<float>& y, std::size_t from, double hz) {
    tt_test::BandPass bp(hz, 1.4, kFs);
    double s = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        const double v = bp.next(y[i]);
        if (i >= from) s += v * v;
    }
    return 10.0 * std::log10(s / static_cast<double>(y.size() - from) + 1e-30);
}

// `mode` 0 Adaptive, 1 Match, steered to `file` (Target = File) or to nothing.
std::unique_ptr<Processor> prepared(float mode, const std::string& file) {
    auto p = make_tonaltrim_plugin();
    p->set_param(kMode, mode);
    p->set_param(kMatchAverage, 1.0f);
    p->set_param(kMatchDepth, 100.0f);
    p->set_param(kDepth, 100.0f);
    p->set_param(kTonal, 100.0f);
    p->set_param(kTarget, file.empty() ? 0.0f : 3.0f);
    std::string err;
    if (!file.empty() && !p->files()->load(0, file, err)) {
        std::fprintf(stderr, "load: %s\n", err.c_str());
        std::abort();
    }
    if (!p->prepare(kFs, kBlock, 2)) std::abort();
    return p;
}

// 4.5 kHz against 150 Hz in the render of `x`, from `from` on.
double tilt_of(Processor& p, const Chans& x, std::size_t from) {
    const Chans y = render(p, x);
    return band_db(y[0], from, 4500.0) - band_db(y[0], from, 150.0);
}

int test_both_modes_steer_to_the_recording(const fs::path& dir, const std::string& white_wav) {
    // Nothing is designed from under 8 s of signal; the filter is in by 9 s.
    const Chans x = noise(13.0, true, 7);
    const auto from = static_cast<std::size_t>(9.5 * kFs);
    // Match: white noise stands 3 dB per octave over the pink input, 14.7 dB
    // from 150 Hz to 4.5 kHz, inside the default match_range (+-12 dB a point).
    const double flat = tilt_of(*prepared(1.0f, ""), x, from);
    const double steered = tilt_of(*prepared(1.0f, white_wav), x, from);
    std::printf("Match, a white-noise recording as the target: 4.5 kHz minus 150 Hz %.2f -> %.2f dB\n", flat, steered);
    CHECK(steered > flat + 6.0);

    // Adaptive (Depth and Tonal at 100 %), the recording itself: Range is 3 dB
    // a band either way, so the top comes up and the bottom goes down by a
    // few dB, not by 14.
    const double plain = tilt_of(*prepared(0.0f, ""), x, from);
    const double trimmed = tilt_of(*prepared(0.0f, white_wav), x, from);
    std::printf("Adaptive, the same recording: 4.5 kHz minus 150 Hz %.2f -> %.2f dB\n", plain, trimmed);
    CHECK(trimmed > plain + 1.0);

    // Adaptive, the same measurement as Match's own JSON, 598 points: the
    // file the audit loaded, which did nothing here.
    std::vector<double> hz, db;
    std::string err;
    CHECK(read_tonaltrim_reference(white_wav, hz, db, err));
    CHECK(hz.size() > tt::kMaxTargetPoints);
    // On the band Match has without a role (80 Hz .. 6 kHz), which is also what
    // the adaptive mode takes from the recording itself.
    std::vector<double> mid_hz, mid_db;
    for (std::size_t i = 0; i < hz.size(); ++i) {
        if (hz[i] < 79.99 || hz[i] > 6000.1) continue;
        mid_hz.push_back(hz[i]);
        mid_db.push_back(db[i]);
    }
    CHECK(mid_hz.size() == 598);
    hz = mid_hz;
    db = mid_db;
    std::string json = "{\"bands_hz\":[";
    for (std::size_t i = 0; i < hz.size(); ++i) json += (i ? "," : "") + std::to_string(hz[i]);
    json += "],\"db\":[";
    for (std::size_t i = 0; i < db.size(); ++i) json += (i ? "," : "") + std::to_string(db[i]);
    json += "]}";
    const std::string dense = (dir / "dense.json").string();
    std::ofstream(dense, std::ios::binary) << json;
    const double by_json = tilt_of(*prepared(0.0f, dense), x, from);
    std::printf("Adaptive, that measurement as a 598-point JSON: %.2f -> %.2f dB\n", plain, by_json);
    CHECK(by_json > plain + 1.0);
    CHECK_LE(std::fabs(by_json - trimmed), 0.5, "the recording and its own measurement as JSON, dB");
    return 0;
}

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / ("sonora_tonaltrim_reference_" + std::to_string(std::rand()) + "_" +
                                                       std::to_string(reinterpret_cast<std::uintptr_t>(&dir)));
    fs::create_directories(dir);
    const std::string pink_wav = wav(dir, "pink.wav", noise(20.0, true, 3));
    const std::string white_wav = wav(dir, "white.wav", noise(20.0, false, 4));
    int r = test_pink_and_white_measure_as_they_are(pink_wav, white_wav);
    r = r != 0 ? r : test_slot_takes_recordings_and_says_why_not(dir, pink_wav);
    r = r != 0 ? r : test_both_modes_steer_to_the_recording(dir, white_wav);
    std::error_code ec;
    fs::remove_all(dir, ec);
    if (r == 0) std::printf("test_native_tonaltrim_reference_file: pass\n");
    return r;
}
