// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/reference_probe.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "sonora/audio_file_reader.h"

namespace sonora::ui_tone_match {

namespace {

constexpr int64_t kChunkFrames = 16384;

struct Accumulator {
    ReferenceInfo* info = nullptr;
    int64_t frames_per_column = 1;
    int64_t frames_per_block = 1;
    int64_t block_fill = 0;
    double block_sum = 0.0;

    void push(int64_t frame, float mono) {
        const std::size_t col = static_cast<std::size_t>(frame / frames_per_column);
        if (col < info->min_peaks.size()) {
            info->min_peaks[col] = std::min(info->min_peaks[col], mono);
            info->max_peaks[col] = std::max(info->max_peaks[col], mono);
        }
        block_sum += double(mono) * double(mono);
        if (++block_fill == frames_per_block) flush();
    }
    void flush() {
        if (block_fill == 0) return;
        info->block_energy.push_back(block_sum / double(block_fill));
        block_fill = 0;
        block_sum = 0.0;
    }
};

}  // namespace

ReferenceInfo probe_reference(const std::string& path) {
    ReferenceInfo info;
    info.path = path;
    info.name = std::filesystem::path(path).filename().string();
    AudioFileReader reader;
    std::string error;
    if (!reader.open(path, error)) {
        info.error = error.empty() ? "This file cannot be read as audio." : error;
        return info;
    }
    const int64_t frames = reader.frames();
    const uint32_t rate = reader.sample_rate();
    const uint16_t channels = reader.channels();
    if (frames <= 0 || rate == 0 || channels == 0) {
        info.error = "This file cannot be read as audio.";
        return info;
    }
    info.sample_rate = double(rate);
    info.length_s = double(frames) / double(rate);
    info.min_peaks.assign(kOverviewColumns, 0.0f);
    info.max_peaks.assign(kOverviewColumns, 0.0f);

    Accumulator acc;
    acc.info = &info;
    acc.frames_per_column = std::max<int64_t>(1, (frames + kOverviewColumns - 1) / kOverviewColumns);
    acc.frames_per_block = std::max<int64_t>(1, int64_t(kBlockSeconds * double(rate)));

    std::vector<float> buf(static_cast<std::size_t>(kChunkFrames) * channels);
    for (int64_t at = 0; at < frames;) {
        const int64_t n = reader.read(at, std::min(kChunkFrames, frames - at), buf.data());
        if (n <= 0) {
            info.error = "This file cannot be read as audio.";
            return info;
        }
        for (int64_t i = 0; i < n; ++i) {
            double sum = 0.0;
            for (uint16_t c = 0; c < channels; ++c) sum += buf[static_cast<std::size_t>(i) * channels + c];
            acc.push(at + i, static_cast<float>(sum / channels));
        }
        at += n;
    }
    acc.flush();
    info.ok = true;
    return info;
}

double suggest_region_start(const ReferenceInfo& info, double length_s) {
    const std::size_t window = static_cast<std::size_t>(std::llround(length_s / kBlockSeconds));
    const auto& e = info.block_energy;
    if (window == 0 || e.size() <= window) return 0.0;
    double sum = 0.0;
    for (std::size_t i = 0; i < window; ++i) sum += e[i];
    double best = sum;
    std::size_t best_at = 0;
    for (std::size_t i = window; i < e.size(); ++i) {
        sum += e[i] - e[i - window];
        if (sum > best) {
            best = sum;
            best_at = i - window + 1;
        }
    }
    return double(best_at) * kBlockSeconds;
}

bool region_is_silent(const ReferenceInfo& info, double start_s, double end_s) {
    const auto& e = info.block_energy;
    if (e.empty()) return true;
    const std::size_t a = static_cast<std::size_t>(std::max(0.0, start_s) / kBlockSeconds);
    const std::size_t b = std::min(e.size(), static_cast<std::size_t>(std::ceil(end_s / kBlockSeconds)));
    if (b <= a) return true;
    double sum = 0.0;
    for (std::size_t i = a; i < b; ++i) sum += e[i];
    return std::sqrt(sum / double(b - a)) < kSilentRms;
}

}  // namespace sonora::ui_tone_match
