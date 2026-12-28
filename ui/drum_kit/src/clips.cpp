// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_drum_kit/clips.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <system_error>
#include <vector>

#include "sonora/audio_file_reader.h"
#include "sonora/wav_writer.h"

namespace sonora::ui_drum_kit {
namespace fs = std::filesystem;

namespace {

bool write_clip(const std::string& out, std::uint32_t rate, std::uint16_t channels, const float* audio,
                std::size_t frames, std::string& error) {
    WavWriter w;
    if (!w.open(out, rate, channels, WavWriter::Format::Float32, 0) || !w.write(audio, frames) || !w.close()) {
        error = "the preview could not be written";
        return false;
    }
    return true;
}

}  // namespace

std::string new_clip_path(const std::string& dir) {
    static std::atomic<unsigned> counter{0};
    std::error_code ec;
    fs::create_directories(dir, ec);
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    return (fs::path(dir) / ("clip-" + std::to_string(tick) + "-" + std::to_string(counter++) + ".wav")).string();
}

bool write_sample_clip(const drumkit::DrumKit& kit, drumkit::Drum drum, const std::string& out, std::string& error) {
    // The loudest layer: what the ear judges the kit by.
    const drumkit::Sample* best = nullptr;
    for (const drumkit::Sample& s : kit.samples)
        if (s.drum == drum && (!best || s.layer > best->layer)) best = &s;
    if (!best) {
        error = "the kit has no such drum";
        return false;
    }
    return write_clip(out, drumkit::kKitRate, static_cast<std::uint16_t>(kit.channels), best->audio.data(),
                      best->frames(kit.channels), error);
}

bool write_song_clip(const std::string& source, std::int64_t onset_frame, double seconds, const std::string& out,
                     std::string& error) {
    AudioFileReader r;
    if (!r.open(source, error)) return false;
    const std::int64_t start = std::max<std::int64_t>(0, onset_frame - r.sample_rate() / 2);
    const std::int64_t want = std::min<std::int64_t>(static_cast<std::int64_t>(seconds * r.sample_rate()),
                                                     r.frames() - start);
    if (want <= 0) {
        error = "the hit is past the end of the song";
        return false;
    }
    std::vector<float> audio(static_cast<std::size_t>(want) * r.channels());
    const std::int64_t got = r.read(start, want, audio.data());
    if (got <= 0) {
        error = "the song could not be read";
        return false;
    }
    return write_clip(out, r.sample_rate(), r.channels(), audio.data(), static_cast<std::size_t>(got), error);
}

}  // namespace sonora::ui_drum_kit
