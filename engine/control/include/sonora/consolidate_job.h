// SPDX-License-Identifier: GPL-3.0-or-later
//
// One consolidate render on a worker thread (ADR-0031 §6): the control
// server starts it from session.consolidate, reads its progress each tick,
// and commits the file to the document on its own thread once it is done.
// A batch (ADR-0288) renders its tracks one after another on the same
// worker; the files are committed together, or removed together.
// Never the audio thread, which it does not touch.
#pragma once

#include <atomic>
#include <functional>
#include <cstdint>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "sonora/consolidate.h"
#include "sonora/consolidate_batch.h"

namespace sonora {

class ConsolidateJob {
public:
    // render_range() by default; tests inject a render that fails or waits.
    using RenderFn = std::function<bool(const model::Snapshot&, const std::string&,
                                        const ConsolidateRequest&, const ConsolidateHooks&,
                                        RenderedRange&, std::string&)>;
    explicit ConsolidateJob(RenderFn render = nullptr);
    ConsolidateJob(const ConsolidateJob&) = delete;
    ConsolidateJob& operator=(const ConsolidateJob&) = delete;
    // Cancels and joins, so a render never outlives the server.
    ~ConsolidateJob();

    struct Result {
        bool ok = false;
        bool cancelled = false;
        ConsolidateRequest request;   // as resolved by consolidate_check()
        RenderedRange rendered;
        // Every track rendered, the first one included; on a failure or a
        // cancel mid-batch the worker has already removed their files.
        std::vector<ConsolidateBatchItem> items;
        model::Id failed_track = 0;
        std::size_t tracks = 0;       // how many the job was started with   // the track whose render failed
        std::string session_dir;
        std::string error;
    };

    // Only when not active().
    void set_render(RenderFn render) {
        if (render) render_ = std::move(render);
    }
    // ConsolidateHooks::declick_frames of every render.
    void set_declick_frames(uint32_t frames) { declick_frames_ = frames; }

    // True from start() until collect(). The control thread's.
    bool active() const { return active_; }
    // Renders `request` of `snapshot` into `session_dir`. Only when not active().
    void start(model::Snapshot snapshot, std::string session_dir, ConsolidateRequest request);
    // Renders each request in turn, as one job with one progress.
    void start(model::Snapshot snapshot, std::string session_dir,
               std::vector<ConsolidateRequest> requests);
    void cancel() { cancel_.store(true, std::memory_order_relaxed); }
    // The fraction rendered, in thousandths, over every track of the job.
    uint32_t permille() const { return permille_.load(std::memory_order_relaxed); }
    // The track being rendered.
    model::Id current_track() const { return current_.load(std::memory_order_relaxed); }
    bool finished() const { return finished_.load(std::memory_order_acquire); }
    // Joins the worker and hands over what it made. Only when finished().
    Result collect();

private:
    void run(const model::Snapshot& snapshot, const std::vector<ConsolidateRequest>& requests);

    RenderFn render_;
    uint32_t declick_frames_ = 0;
    std::thread worker_;
    std::atomic<model::Id> current_{0};
    std::atomic<bool> cancel_{false};
    std::atomic<bool> finished_{false};
    std::atomic<uint32_t> permille_{0};
    bool active_ = false;
    Result result_;
};

}  // namespace sonora
