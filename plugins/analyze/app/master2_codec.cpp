// SPDX-License-Identifier: GPL-3.0-or-later
#include "master2_codec.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <system_error>
#include <vector>

#include "sonora/audio_file_reader.h"
#include "sonora/dsp/loudness.h"
#include "sonora/lossy_export.h"
#include "sonora/wav_writer.h"

namespace sonora::analyze::app {

namespace {

namespace fs = std::filesystem;
constexpr std::size_t kBlock = 4096;

// Both scratch files, gone however the check ends.
struct Scratch {
    std::string wav, mp3;
    Scratch() {
        static std::atomic<unsigned> counter{0};
        std::error_code ec;
        const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
        const fs::path base = fs::temp_directory_path(ec) /
                              ("sonora-master2-codec-" + std::to_string(tick) + "-" + std::to_string(counter++));
        wav = base.string() + ".wav";
        mp3 = base.string() + ".mp3";
    }
    ~Scratch() {
        std::error_code ec;
        fs::remove(wav, ec);
        fs::remove(mp3, ec);
    }
};

bool write_wav(const std::string& path, const StereoBuffer& b, std::string& error) {
    WavWriter w;
    bool ok = w.open(path, static_cast<std::uint32_t>(std::lround(b.sample_rate)), 2, WavWriter::Format::Float32, 0);
    std::vector<float> block(2 * kBlock);
    for (std::size_t at = 0; ok && at < b.left.size(); at += kBlock) {
        const std::size_t n = std::min(kBlock, b.left.size() - at);
        for (std::size_t i = 0; i < n; ++i) {
            block[2 * i] = b.left[at + i];
            block[2 * i + 1] = b.right[at + i];
        }
        ok = w.write(block.data(), n);
    }
    ok = ok && w.close();
    if (!ok) error = "the scratch file for the MP3 check could not be written";
    return ok;
}

bool peak_of(const std::string& path, double& dbtp, std::string& error) {
    AudioFileReader r;
    if (!r.open(path, error)) return false;
    dsp::LoudnessMeter meter;
    if (r.channels() != 2 || !meter.prepare(static_cast<double>(r.sample_rate()), 2)) {
        error = "the MP3 came back in a form that cannot be measured";
        return false;
    }
    std::vector<float> block(2 * kBlock), left(kBlock), right(kBlock);
    const std::int64_t total = r.frames();
    for (std::int64_t at = 0; at < total;) {
        const std::int64_t got = r.read(at, std::min<std::int64_t>(kBlock, total - at), block.data());
        if (got <= 0) {
            error = "the MP3 could not be read back";
            return false;
        }
        for (std::size_t i = 0; i < static_cast<std::size_t>(got); ++i) {
            left[i] = block[2 * i];
            right[i] = block[2 * i + 1];
        }
        const float* in[2] = {left.data(), right.data()};
        meter.process(in, static_cast<std::uint32_t>(got));
        at += got;
    }
    dbtp = meter.true_peak_dbtp();
    return true;
}

}  // namespace

bool mp3_true_peak(const StereoBuffer& master, double& dbtp, std::string& error) {
    LossyRegistry codecs;
    if (!register_builtin_lossy_codecs(codecs, error)) return false;
    if (!codecs.available(LossyCodec::Mp3)) {
        error = "this build has no MP3 encoder";
        return false;
    }
    const Scratch files;
    return write_wav(files.wav, master, error) &&
           export_lossy(files.wav, files.mp3, LossyCodec::Mp3, kCheckBitrate, ExportMeta{}, 0.0, codecs, error) &&
           peak_of(files.mp3, dbtp, error);
}

}  // namespace sonora::analyze::app
