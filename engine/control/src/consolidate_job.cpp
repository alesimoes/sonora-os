// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/consolidate_job.h"

#include <utility>

namespace sonora {

ConsolidateJob::ConsolidateJob(RenderFn render)
    : render_(render ? std::move(render) : RenderFn(render_range)) {}

ConsolidateJob::~ConsolidateJob() {
    cancel();
    if (worker_.joinable()) worker_.join();
}

void ConsolidateJob::start(model::Snapshot snapshot, std::string session_dir,
                           ConsolidateRequest request) {
    std::vector<ConsolidateRequest> one;
    one.push_back(std::move(request));
    start(std::move(snapshot), std::move(session_dir), std::move(one));
}

void ConsolidateJob::start(model::Snapshot snapshot, std::string session_dir,
                           std::vector<ConsolidateRequest> requests) {
    cancel_.store(false, std::memory_order_relaxed);
    finished_.store(false, std::memory_order_relaxed);
    permille_.store(0, std::memory_order_relaxed);
    current_.store(requests.empty() ? 0 : requests.front().track, std::memory_order_relaxed);
    result_ = Result{};
    if (!requests.empty()) result_.request = requests.front();
    result_.session_dir = std::move(session_dir);
    result_.tracks = requests.size();
    active_ = true;
    worker_ = std::thread([this, snap = std::move(snapshot), rqs = std::move(requests)]() {
        run(snap, rqs);
        finished_.store(true, std::memory_order_release);
    });
}

void ConsolidateJob::run(const model::Snapshot& snap, const std::vector<ConsolidateRequest>& rqs) {
    const double n = static_cast<double>(rqs.size());
    result_.ok = true;
    for (std::size_t i = 0; i < rqs.size(); ++i) {
        const ConsolidateRequest& rq = rqs[i];
        current_.store(rq.track, std::memory_order_relaxed);
        ConsolidateHooks hooks;
        hooks.declick_frames = declick_frames_;
        hooks.cancel = &cancel_;
        hooks.progress = [this, i, n](double f) {
            permille_.store(static_cast<uint32_t>((static_cast<double>(i) + f) / n * 1000.0),
                            std::memory_order_relaxed);
        };
        ConsolidateBatchItem item;
        item.request = rq;
        // A cancel between two tracks stops the batch as one inside a track does.
        const bool stopped = i > 0 && cancel_.load(std::memory_order_relaxed);
        if (stopped) result_.error = "consolidate was cancelled; nothing was changed";
        if (stopped || !render_(snap, result_.session_dir, rq, hooks, item.rendered, result_.error)) {
            // No file of a batch outlives its failure, even if the server dies.
            consolidate_remove_files(result_.session_dir, result_.items);
            result_.ok = false;
            result_.failed_track = rq.track;
            return;
        }
        result_.items.push_back(std::move(item));
    }
    if (!result_.items.empty()) result_.rendered = result_.items.front().rendered;
}

ConsolidateJob::Result ConsolidateJob::collect() {
    if (worker_.joinable()) worker_.join();
    active_ = false;
    // Read here, not when the render ended: a cancel that arrived after the
    // last block still means the operator does not want the result.
    result_.cancelled = cancel_.load(std::memory_order_relaxed);
    return std::move(result_);
}

}  // namespace sonora
