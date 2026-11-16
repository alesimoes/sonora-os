// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/loop_preview/loop_preview_service.h"

#include <algorithm>
#include <utility>

#include "sonora/command.h"

namespace sonora::loop_preview {

LoopPreviewService::LoopPreviewService(LoopPreviewDeps deps)
    : deps_(std::move(deps)),
      voice_(deps_.sample_rate),
      renderer_(deps_.sample_rate, deps_.stretcher) {}

LoopPreviewService::~LoopPreviewService() {
    cancel_.store(true, std::memory_order_relaxed);
    if (worker_.joinable()) worker_.join();
}

void LoopPreviewService::ended(std::uint32_t id, api::LoopPreviewEnd why) {
    if (id != 0) pending_.push_back({id, static_cast<std::uint32_t>(why)});
}

void LoopPreviewService::abandon_job(api::LoopPreviewEnd why) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cancel_.store(true, std::memory_order_relaxed);
        // Still decoding: it never sounded, so its end is said from here;
        // the worker sees cancel_ under this lock and posts nothing.
        if (job_id_ != 0 && !job_settled_) ended(job_id_, why);
        job_settled_ = true;
        job_id_ = 0;
    }
    if (worker_.joinable()) worker_.join();
    cancel_.store(false, std::memory_order_relaxed);
}

bool LoopPreviewService::start(const std::string& argument, std::string& why) {
    api::LoopPreviewRequest req;
    if (!api::parse_loop_preview_argument(argument, req, why)) return false;
    if (deps_.recording && deps_.recording()) {
        why = api::loop_preview_recording_refusal();
        return false;
    }
    if (!probe_loop(req.path, deps_.sample_rate, req.ratio_micro, api::kLoopPreviewMaxSeconds,
                    why)) {
        return false;
    }
    abandon_job(api::LoopPreviewEnd::Replaced);
    std::uint32_t id = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        id = ++next_id_;
        if (id == 0) id = ++next_id_;  // 0 means "none" in the voice
        paths_[id] = req.path;
        job_id_ = id;
        job_settled_ = false;
    }
    const float gain = static_cast<float>(req.gain_milli) / api::kLoopPreviewUnityGain;
    worker_ = std::thread(&LoopPreviewService::run, this, req.path, req.ratio_micro, gain, id);
    return true;
}

void LoopPreviewService::run(std::string path, std::uint32_t ratio, float gain,
                             std::uint32_t id) {
    std::shared_ptr<const stretch::Planar> audio;
    std::string why;
    const bool ok = renderer_.render(path, ratio, cancel_, audio, why);
    std::lock_guard<std::mutex> lock(mutex_);
    if (cancel_.load(std::memory_order_relaxed) || job_id_ != id) return;
    job_settled_ = true;
    const auto frames = ok ? static_cast<std::int64_t>((*audio)[0].size()) : 0;
    // A file that passed the probe and then failed, or came out longer
    // than the buffer: it played nothing, so it is over.
    if (!ok || frames > voice_.capacity_frames()) {
        ended(id, api::LoopPreviewEnd::Finished);
        return;
    }
    std::uint32_t withdrawn = 0;
    const int slot = voice_.writable_slot(withdrawn);
    ended(withdrawn, api::LoopPreviewEnd::Replaced);
    std::copy((*audio)[0].begin(), (*audio)[0].end(), voice_.channel(slot, 0));
    std::copy((*audio)[1].begin(), (*audio)[1].end(), voice_.channel(slot, 1));
    voice_.post_start(slot, frames, gain, id);
}

bool LoopPreviewService::stop() {
    abandon_job(api::LoopPreviewEnd::Stopped);
    std::lock_guard<std::mutex> lock(mutex_);
    ended(voice_.post_end(api::LoopPreviewEnd::Stopped), api::LoopPreviewEnd::Stopped);
    return true;
}

void LoopPreviewService::close() {
    abandon_job(api::LoopPreviewEnd::Closed);
    std::lock_guard<std::mutex> lock(mutex_);
    ended(voice_.post_end(api::LoopPreviewEnd::Closed), api::LoopPreviewEnd::Closed);
}

bool LoopPreviewService::settled() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return job_settled_;
}

void LoopPreviewService::follow() {
    std::vector<VoiceEnd> ends;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        ends.swap(pending_);
    }
    VoiceEnd e;
    while (voice_.pop_end(e)) ends.push_back(e);
    for (const VoiceEnd& end : ends) {
        api::LoopPreviewEnded ev;
        ev.why = static_cast<api::LoopPreviewEnd>(end.why);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto it = paths_.find(end.id);
            if (it == paths_.end()) continue;  // already said
            ev.path = it->second;
            paths_.erase(it);
        }
        if (deps_.announce) deps_.announce(api::to_event(ev));
    }
}

bool install_loop_preview(CommandRegistry& registry, std::unique_ptr<LoopPreviewService>& out,
                          LoopPreviewDeps deps) {
    out.reset();
    if (deps.sample_rate == 0) return false;
    if (find_command(api::kCommandStartLoopPreview) == nullptr ||
        find_command(api::kCommandStopLoopPreview) == nullptr) {
        return false;
    }
    out = std::make_unique<LoopPreviewService>(std::move(deps));
    LoopPreviewService* service = out.get();
    return registry.install(api::kCommandStartLoopPreview,
                            ExplainingHandler([service](const CommandContext& ctx,
                                                        std::string& why) {
                                return service->start(ctx.argument, why);
                            })) &&
           registry.install(api::kCommandStopLoopPreview,
                            CommandHandler([service](const CommandContext&) {
                                return service->stop();
                            }));
}

}  // namespace sonora::loop_preview
