// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/reference_analysis.h"

#include <algorithm>
#include <cstdint>
#include <vector>

#include "sonora/audio_file_reader.h"

namespace sonora::ui {

namespace {

constexpr int64_t kChunkFrames = 65536;

ReferenceAnalysis refused(std::string why) {
    ReferenceAnalysis a;
    a.error = std::move(why);
    return a;
}

}  // namespace

ReferenceAnalysis analyse_reference(const std::string& path, const std::atomic<bool>& cancel) {
    AudioFileReader reader;
    std::string error;
    if (!reader.open(path, error)) {
        return refused(error.empty() ? "This file cannot be read as audio." : error);
    }
    const int64_t frames = reader.frames();
    const uint32_t rate = reader.sample_rate();
    const uint16_t channels = reader.channels();
    if (frames <= 0 || rate == 0 || channels == 0) return refused("This file holds no audio.");
    if (channels > 2) return refused("Only mono and stereo files can be a reference.");

    spectral_match::CurveAverager averager;
    if (!averager.prepare(rate, 1)) return refused("A reference needs 44.1 kHz or more.");

    std::vector<float> mixed(static_cast<std::size_t>(kChunkFrames) * channels);
    std::vector<float> left(kChunkFrames), right(kChunkFrames);
    for (int64_t at = 0; at < frames;) {
        if (cancel.load()) return refused("Stopped before the end of the file.");
        const int64_t n = reader.read(at, std::min(kChunkFrames, frames - at), mixed.data());
        if (n <= 0) return refused("The file ends early or is damaged.");
        for (int64_t i = 0; i < n; ++i) {
            left[static_cast<std::size_t>(i)] = mixed[static_cast<std::size_t>(i * channels)];
            // A mono record plays on both sides, so both count.
            right[static_cast<std::size_t>(i)] = mixed[static_cast<std::size_t>(i * channels + channels - 1)];
        }
        const float* const planes[2] = {left.data(), right.data()};
        averager.push(planes, 1, static_cast<std::size_t>(n));
        at += n;
    }
    if (averager.windows() == 0) return refused("The file is silent, or shorter than half a second.");

    ReferenceAnalysis a;
    a.ok = true;
    a.sample_rate = rate;
    a.length_s = static_cast<double>(frames) / rate;
    a.db = spectral_match::curve_db(averager.mean(0));
    return a;
}

}  // namespace sonora::ui
