// SPDX-License-Identifier: GPL-3.0-or-later
//
// loop.preview.start / loop.preview.stop on the control server (ADR-0260,
// ADR-0275). A start is refused at once, in the reply, while a take records
// or starts, for a file that does not decode and for one longer than the
// preview buffer once stretched; otherwise a worker decodes and stretches it
// (PreviewRenderer) and posts it to the voice. The voice is the audio
// thread's; the server sums it into the monitor bus after the session mix
// (voice().process()) and calls follow() each control turn, which turns
// every end into a LoopPreviewEnded event.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/loop_preview.h"
#include "sonora/elastic/elastic_job.h"
#include "sonora/loop_preview/preview_render.h"
#include "sonora/loop_preview/preview_voice.h"

namespace sonora {
class CommandRegistry;
}

namespace sonora::loop_preview {

// What the commands read of the server, injected so a test drives them alone.
struct LoopPreviewDeps {
    std::uint32_t sample_rate = 0;            // the session's
    std::function<bool()> recording;          // a take is open or asked for
    elastic::StretcherFactory stretcher;      // empty: a linear resampler
    // LoopPreviewEnded, as the server posts its events. Control thread.
    std::function<void(const api::EngineEvent&)> announce;
};

class LoopPreviewService {
public:
    // Allocates the voice's buffers: call it when the session is built.
    explicit LoopPreviewService(LoopPreviewDeps deps);
    LoopPreviewService(const LoopPreviewService&) = delete;
    LoopPreviewService& operator=(const LoopPreviewService&) = delete;
    // Cancels and joins the worker, so it never outlives the server.
    ~LoopPreviewService();

    // The audio thread's.
    PreviewVoice& voice() { return voice_; }

    // The handlers: false, with the contract's wording, for a refusal.
    bool start(const std::string& argument, std::string& why);
    bool stop();
    // The session closes or another opens: whatever plays or is being
    // prepared ends Closed.
    void close();
    // Control thread, each turn: the ends, as events.
    void follow();

    // For the tests: the worker finished its job (published or failed).
    bool settled() const;
    const PreviewRenderer& renderer() const { return renderer_; }

private:
    void ended(std::uint32_t id, api::LoopPreviewEnd why);  // under mutex_
    void abandon_job(api::LoopPreviewEnd why);               // joins
    void run(std::string path, std::uint32_t ratio, float gain, std::uint32_t id);

    LoopPreviewDeps deps_;
    PreviewVoice voice_;
    PreviewRenderer renderer_;  // the worker's alone; one job at a time

    mutable std::mutex mutex_;
    std::map<std::uint32_t, std::string> paths_;  // id -> file, until it ends
    std::vector<VoiceEnd> pending_;               // ends not from the voice
    std::uint32_t next_id_ = 0;
    std::uint32_t job_id_ = 0;                    // 0: no job
    bool job_settled_ = true;
    std::atomic<bool> cancel_{false};
    std::thread worker_;
};

// Installs both commands, building `out`; the server announces
// kCapabilityLoopPreview when this returns true. False when the catalog
// lacks them or the session rate is 0.
bool install_loop_preview(CommandRegistry& registry, std::unique_ptr<LoopPreviewService>& out,
                          LoopPreviewDeps deps);

}  // namespace sonora::loop_preview
