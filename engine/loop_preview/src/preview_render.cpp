// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/loop_preview/preview_render.h"

#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

#include "sonora/api/loop_preview.h"
#include "sonora/audio_import.h"
#include "sonora/stretch/warp_map.h"
#include "sonora/wav_reader.h"

namespace sonora::loop_preview {
namespace {

constexpr std::size_t kCacheEntries = 2;  // each up to 60 s of stereo
constexpr std::int64_t kReadBlock = 16384;

std::int64_t at_rate(std::int64_t frames, std::uint32_t from, std::uint32_t to,
                     std::uint16_t channels) {
    if (from == to) return frames;
    return Resampler(from, to, channels).output_frames(frames);
}

std::uint64_t fnv1a(const stretch::Planar& audio) {
    std::uint64_t h = 1469598103934665603ull;
    for (const auto& ch : audio) {
        const auto* bytes = reinterpret_cast<const unsigned char*>(ch.data());
        for (std::size_t i = 0; i < ch.size() * sizeof(float); ++i) {
            h = (h ^ bytes[i]) * 1099511628211ull;
        }
    }
    return h;
}

}  // namespace

bool needs_stretch(std::uint32_t ratio_micro) {
    const std::int64_t d = static_cast<std::int64_t>(ratio_micro) - api::kLoopPreviewUnityRatio;
    return (d < 0 ? -d : d) > kUnityTolerance;
}

std::int64_t stretched_frames(std::int64_t frames, std::uint32_t ratio_micro) {
    if (!needs_stretch(ratio_micro) || ratio_micro == 0) return frames;
    return static_cast<std::int64_t>(
        std::llround(static_cast<double>(frames) * api::kLoopPreviewUnityRatio / ratio_micro));
}

stretch::Algorithm algorithm_for(std::int64_t frames, std::uint32_t sample_rate) {
    return frames > static_cast<std::int64_t>(kRhythmicMaxSeconds) * sample_rate
               ? stretch::Algorithm::Varispeed
               : stretch::Algorithm::Rhythmic;
}

bool probe_loop(const std::string& path, std::uint32_t session_rate, std::uint32_t ratio_micro,
                std::uint32_t max_seconds, std::string& why) {
    AudioInfo info;
    std::string cause;
    if (!probe_audio(path, info, cause)) {
        why = api::loop_preview_undecodable_refusal(path, cause);
        return false;
    }
    const std::int64_t frames = stretched_frames(
        at_rate(info.frames, info.sample_rate, session_rate, info.channels), ratio_micro);
    if (frames > static_cast<std::int64_t>(max_seconds) * session_rate) {
        const auto seconds =
            static_cast<std::uint32_t>((frames + session_rate - 1) / session_rate);
        why = api::loop_preview_too_long_refusal(seconds);
        return false;
    }
    return true;
}

PreviewRenderer::PreviewRenderer(std::uint32_t session_rate, elastic::StretcherFactory stretcher)
    : rate_(session_rate), stretcher_(std::move(stretcher)) {}

bool PreviewRenderer::decode(const std::string& path, const std::atomic<bool>& cancel,
                             stretch::Planar& out, std::string& why) const {
    WavReader reader;
    if (!reader.open(path, why)) return false;
    const std::uint16_t channels = reader.channels();
    std::vector<float> interleaved;
    std::vector<float> block(static_cast<std::size_t>(kReadBlock) * channels);
    std::unique_ptr<Resampler> resampler;
    if (reader.sample_rate() != rate_) {
        resampler = std::make_unique<Resampler>(reader.sample_rate(), rate_, channels);
    }
    for (std::int64_t at = 0; at < reader.frames(); at += kReadBlock) {
        if (cancel.load(std::memory_order_relaxed)) {
            why = "cancelled";
            return false;
        }
        const std::int64_t got = reader.read(at, kReadBlock, block.data());
        if (got <= 0) {
            why = "the file ends before its header says it does";
            return false;
        }
        if (resampler) {
            resampler->push(block.data(), static_cast<std::size_t>(got), interleaved);
        } else {
            interleaved.insert(interleaved.end(), block.begin(), block.begin() + got * channels);
        }
    }
    if (resampler) resampler->finish(reader.frames(), interleaved);
    const std::size_t frames = interleaved.size() / channels;
    out.assign(2, std::vector<float>(frames));
    for (std::size_t i = 0; i < frames; ++i) {
        out[0][i] = interleaved[i * channels];
        // a mono loop plays in both ears; past two channels only the front pair
        out[1][i] = interleaved[i * channels + (channels > 1 ? 1 : 0)];
    }
    return true;
}

bool PreviewRenderer::stretch(const stretch::Planar& in, std::uint32_t ratio_micro,
                              const std::atomic<bool>& cancel, stretch::Planar& out,
                              std::string& why) {
    const auto frames = static_cast<std::int64_t>(in[0].size());
    const std::int64_t target = stretched_frames(frames, ratio_micro);
    // One marker at the loop's last frame: only its own length is stretched.
    stretch::WarpMap map;
    if (frames < 2 || target < 2 || !map.set(frames, {{frames - 1, target - 1}}, why)) {
        if (why.empty()) why = "the loop is too short to stretch";
        return false;
    }
    std::unique_ptr<stretch::Stretcher> s =
        stretcher_ ? stretcher_(rate_, cancel) : std::make_unique<stretch::LinearResampleStretcher>();
    if (!s) {
        why = "no stretcher";
        return false;
    }
    ++stretches_;
    return s->process(in, map, algorithm_for(frames, rate_), out, why);
}

bool PreviewRenderer::render(const std::string& path, std::uint32_t ratio_micro,
                             const std::atomic<bool>& cancel,
                             std::shared_ptr<const stretch::Planar>& out, std::string& why) {
    stretch::Planar decoded;
    if (!decode(path, cancel, decoded, why)) return false;
    const std::uint64_t hash = fnv1a(decoded);
    const std::uint32_t key = needs_stretch(ratio_micro) ? ratio_micro : api::kLoopPreviewUnityRatio;
    for (const Entry& e : cache_) {
        if (e.hash == hash && e.ratio == key) {
            out = e.audio;
            return true;
        }
    }
    auto audio = std::make_shared<stretch::Planar>();
    if (key == api::kLoopPreviewUnityRatio) {
        *audio = std::move(decoded);
    } else if (!stretch(decoded, key, cancel, *audio, why)) {
        return false;
    }
    if (cancel.load(std::memory_order_relaxed)) {
        why = "cancelled";
        return false;
    }
    cache_.push_front({hash, key, audio});
    if (cache_.size() > kCacheEntries) cache_.pop_back();
    out = std::move(audio);
    return true;
}

}  // namespace sonora::loop_preview
