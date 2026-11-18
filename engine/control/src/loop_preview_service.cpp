// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/loop_preview_service.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "sonora/audio_import.h"
#include "sonora/wav_reader.h"

namespace sonora {

namespace {

constexpr int64_t kReadFrames = 8192;

// The rate the file is read as so that converting it to `rate` plays it
// `ratio_micro` times as fast: the Varispeed of the research note.
uint32_t varispeed_rate(uint32_t file_rate, uint32_t ratio_micro) {
    const uint32_t off = ratio_micro > api::kLoopPreviewUnityRatio
                             ? ratio_micro - api::kLoopPreviewUnityRatio
                             : api::kLoopPreviewUnityRatio - ratio_micro;
    if (off <= kLoopPreviewUnstretchedBand) return file_rate;
    const double r = static_cast<double>(file_rate) * ratio_micro / api::kLoopPreviewUnityRatio;
    return static_cast<uint32_t>(std::llround(r));
}

void spread(const float* interleaved, std::size_t n, uint16_t channels, float* l, float* r) {
    for (std::size_t i = 0; i < n; ++i) {
        l[i] = interleaved[i * channels];
        r[i] = interleaved[i * channels + (channels > 1 ? 1 : 0)];
    }
}

}  // namespace

bool render_loop_preview(const std::string& path, uint32_t ratio_micro, uint32_t rate,
                         std::size_t max_frames, float* l, float* r, std::size_t& frames,
                         std::string& why) {
    frames = 0;
    WavReader reader;
    std::string cause;
    if (!reader.open(path, cause)) {
        why = api::loop_preview_undecodable_refusal(path, cause);
        return false;
    }
    const uint16_t channels = reader.channels();
    const uint32_t in_rate = varispeed_rate(reader.sample_rate(), ratio_micro);
    const bool convert = in_rate != rate;
    std::unique_ptr<Resampler> resampler;
    int64_t out_total = reader.frames();
    if (convert) {
        resampler = std::make_unique<Resampler>(in_rate, rate, channels);
        out_total = resampler->output_frames(reader.frames());
    }
    if (out_total <= 0) {
        why = api::loop_preview_undecodable_refusal(path, "it holds no audio");
        return false;
    }
    if (static_cast<uint64_t>(out_total) > max_frames) {
        const uint64_t seconds = (static_cast<uint64_t>(out_total) + rate - 1) / rate;
        why = api::loop_preview_too_long_refusal(static_cast<uint32_t>(seconds));
        return false;
    }
    std::vector<float> in(static_cast<std::size_t>(kReadFrames) * channels);
    std::vector<float> out;
    for (int64_t at = 0; at < reader.frames();) {
        const int64_t got = reader.read(at, kReadFrames, in.data());
        if (got <= 0) {
            why = api::loop_preview_undecodable_refusal(path, "a read failed");
            return false;
        }
        if (convert) {
            out.clear();
            resampler->push(in.data(), static_cast<std::size_t>(got), out);
            const std::size_t n = std::min(out.size() / channels, max_frames - frames);
            spread(out.data(), n, channels, l + frames, r + frames);
            frames += n;
        } else {
            spread(in.data(), static_cast<std::size_t>(got), channels, l + frames, r + frames);
            frames += static_cast<std::size_t>(got);
        }
        at += got;
    }
    if (convert) {
        out.clear();
        resampler->finish(reader.frames(), out);
        const std::size_t n = std::min(out.size() / channels, max_frames - frames);
        spread(out.data(), n, channels, l + frames, r + frames);
        frames += n;
    }
    return true;
}

LoopPreviewService::LoopPreviewService(uint32_t rate, uint32_t max_seconds)
    : rate_(rate), voice_(static_cast<std::size_t>(rate) * max_seconds) {}

bool LoopPreviewService::start(const std::string& argument, bool take, std::string& why) {
    api::LoopPreviewRequest q;
    if (!api::parse_loop_preview_argument(argument, q, why)) return false;
    if (take) {
        why = api::loop_preview_recording_refusal();
        return false;
    }
    const int slot = voice_.claim();
    if (slot == LoopPreviewVoice::kNoSlot) {
        why = "the last loop preview is still starting; try again";
        return false;
    }
    std::size_t frames = 0;
    if (!render_loop_preview(q.path, q.ratio_micro, rate_, voice_.max_frames(),
                             voice_.channel(slot, 0), voice_.channel(slot, 1), frames, why)) {
        voice_.release(slot);
        return false;
    }
    const float gain = static_cast<float>(q.gain_milli) / api::kLoopPreviewUnityGain;
    const uint32_t id = next_id_++;
    if (!voice_.play(slot, frames, gain, id)) {
        why = "the audio thread is not taking loop previews; is the audio device running?";
        return false;
    }
    playing_[id] = q.path;
    return true;
}

void LoopPreviewService::stop(api::LoopPreviewEnd why) {
    // A full ring holds commands the audio thread has not run yet; nothing
    // waits for it, and Ok stands: a stop with nothing playing is Ok too.
    voice_.stop(static_cast<uint32_t>(why));
}

void LoopPreviewService::follow(const std::function<void(const api::EngineEvent&)>& post) {
    LoopPreviewVoice::Ended e{};
    while (voice_.next_ended(e)) {
        const auto it = playing_.find(e.id);
        if (it == playing_.end()) continue;
        api::LoopPreviewEnded ended;
        ended.why = static_cast<api::LoopPreviewEnd>(e.why);
        ended.path = it->second;
        playing_.erase(it);
        post(api::to_event(ended));
    }
}

}  // namespace sonora
