// SPDX-License-Identifier: GPL-3.0-or-later
//
// One Bounce Mix on behalf of the control server (ui.mixer.bounce): offline
// on a worker thread of its own, or in real time through RealTimeBounce. The
// server starts it from mix.bounce, reads progress each tick and collects the
// outcome on its own thread. Never the audio thread; the real-time mode's
// only audio-thread work is MasterTap::push().
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "sonora/bounce.h"

namespace sonora {

class BounceJob {
public:
    BounceJob() = default;
    BounceJob(const BounceJob&) = delete;
    BounceJob& operator=(const BounceJob&) = delete;
    // Cancels and joins, so a render never outlives the server.
    ~BounceJob();

    struct Result {
        bool ok = false;
        bool cancelled = false;
        BounceResult bounced;
        std::string session_dir;
        std::string error;
    };

    // True from a successful start() until collect(). The control thread's.
    bool active() const { return active_; }
    // The running job records the live mix rather than rendering a copy.
    bool real_time() const { return real_time_ != nullptr; }
    // Starts `opts` on a copy of `snapshot`. False, `error` set, when it
    // cannot (a real-time bounce needs a stopped transport, say); the job is
    // then not active. `inserts`: how an offline render runs plug-in
    // inserts (ADR-0305), kept for the render's life; null refuses them.
    bool start(Session& session, PlaybackController& playback, const model::Snapshot& snapshot,
               const std::string& session_dir, const api::BounceOptions& opts,
               std::string& error, std::shared_ptr<const OfflineInsertsEnv> inserts = nullptr);
    // The counters a real-time bounce reads for its dropouts (ADR-0306);
    // set once, before start().
    void set_dropout_sources(BounceDropoutSources sources) { sources_ = std::move(sources); }
    void cancel();
    // The fraction rendered, in thousandths.
    uint32_t permille() const;
    // True once it ended; then collect() joins and hands the outcome over.
    bool finished();
    Result collect();
    // Cancels and drops the outcome (the file is removed): the session this
    // bounce belonged to is gone. True when one was running.
    bool abandon();

private:
    std::unique_ptr<RealTimeBounce> real_time_;
    BounceDropoutSources sources_;
    std::thread worker_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> finished_{false};
    std::atomic<uint32_t> permille_{0};
    bool active_ = false;
    bool real_time_ended_ = false;
    Result result_;
};

}  // namespace sonora
