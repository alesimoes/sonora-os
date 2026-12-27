// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bounce Mix, the engine's half (ui.mixer.bounce): the mix as playback plays
// it, faders, pan, mutes, sends, buses and automation, written to one
// stereo file in "Bounced Files/".
//
// Offline: a private Session plays the document on the calling thread, which
// is a worker's, as fast as the disk reader serves it. Plug-in inserts run
// in render hosts of the bounce's own (ADR-0305, bounce_offline_inserts.h),
// waited for block by block so none is ever missed; without hosting (no
// OfflineInsertsEnv) a session with an active insert is refused and the
// real-time mode, which records the live master, is the way to bounce it.
//
// Real time: the live session plays and its audio thread pushes the master
// into a MasterTap (a RingBuffer); a worker drains it to disk. A full ring
// is counted as lost frames and the bounce is then refused at the end.
//
// Neither touches the document. Neither runs on the audio thread.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/bounce.h"
#include "sonora/api/bounce_report.h"
#include "sonora/bounce_dropouts.h"
#include "sonora/model/model.h"

namespace sonora {

class Session;
class PlaybackController;
class MasterTap;
struct OfflineInsertsEnv;

struct BounceHooks {
    // The fraction rendered, in (0, 1], from the rendering thread.
    std::function<void(double)> progress;
    // Polled each block; set from another thread to stop. The file is then
    // removed.
    const std::atomic<bool>* cancel = nullptr;
    // How plug-in inserts are run offline; null: they are refused.
    const OfflineInsertsEnv* inserts = nullptr;
    // The live session's PlaybackConfig::declick_frames, so the file has the
    // edges the operator heard (ADR-0386).
    uint32_t declick_frames = 0;
};

struct BounceResult {
    std::string relative_path;   // "Bounced Files/<name>.wav"
    uint64_t frames = 0;
    double integrated_lufs = -200.0;   // of the file as written
    double peak_dbfs = -200.0;         // sample peak of the file as written
    double true_peak_dbtp = -200.0;    // BS.1770 true peak, before any codec or rate change
    double gain_db = 0.0;              // the normalise gain applied, 0 when off
    // How far under the normalise target the peak ceiling kept the file; 0
    // when it was reached, was not asked for, or the mix is silent.
    double target_short_db = 0.0;
    // ADR-0306, real time only: the exact count and the first
    // api::kBounceMaxDropouts positions, filled by the worker, never process().
    uint32_t dropout_count = 0;
    std::vector<api::BounceDropout> dropouts;
    std::string absolute_path;
};

// What the Bounce window shows of the file, in the report's units; not
// present for a mix with a sample that is not a number.
api::BounceMeasure bounce_measure(const BounceResult& result);

inline constexpr const char* kBouncedDir = "Bounced Files";

// The frame after the last region on any audio track's active playlist.
model::Frames bounce_extent(const model::Snapshot& snapshot);

// What a bounce start refuses at once, with its reason: an empty range, and
// for the offline mode an active plug-in insert it cannot run (no
// `inserts`, or one that runs in real time only).
bool bounce_check(const model::Snapshot& snapshot, const api::BounceOptions& opts,
                  std::string& error, const OfflineInsertsEnv* inserts = nullptr);

// Renders offline. `opts.mode` is ignored. On failure `error` says why and
// no file is left behind.
bool bounce_offline(const model::Snapshot& snapshot, const std::string& session_dir,
                    const api::BounceOptions& opts, const BounceHooks& hooks, BounceResult& out,
                    std::string& error);

// Real-time bounce of the live session. Control thread: start(), poll()
// every turn, cancel(). The transport must be stopped when it starts.
class RealTimeBounce {
public:
    // `sources` are the dropout counters only the control thread can read
    // (ADR-0306); poll() samples them.
    RealTimeBounce(Session& session, PlaybackController& playback,
                   BounceDropoutSources sources = {});
    ~RealTimeBounce();

    RealTimeBounce(const RealTimeBounce&) = delete;
    RealTimeBounce& operator=(const RealTimeBounce&) = delete;

    // Locates to the start (waiting for the window, as locate/settle do),
    // opens the file, taps the master and rolls to the end. Refused while a
    // take is open or the transport is not stopped.
    bool start(const model::Snapshot& snapshot, const std::string& session_dir,
               const api::BounceOptions& opts, std::string& error);
    bool running() const { return worker_.joinable(); }
    double progress() const { return progress_.load(std::memory_order_relaxed); }
    // Stops the roll and the worker; the file is removed.
    void cancel();
    // True once it ended: `out` is filled, or `error` says why not
    // (`cancelled` when cancel() did). Joins the worker. Each call also
    // gathers the dropouts so far (ADR-0306): a file with some is kept and
    // reports them in `out`; with stop_on_dropout the first one stops the
    // roll, nothing is kept and `error` is api::bounce_finish()'s report.
    bool poll(BounceResult& out, std::string& error, bool& cancelled);

private:
    struct Run;
    void work();
    void release_tap();
    void sample_dropouts();
    void end_report(BounceResult& out, std::string& error);
    void check_lead();

    Session& session_;
    PlaybackController& playback_;
    std::unique_ptr<MasterTap> tap_;
    std::unique_ptr<Run> run_;
    BounceDropoutCollector dropouts_;
    bool stopped_for_dropout_ = false;
    bool lead_changed_ = false;
    std::thread worker_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> finished_{false};
    std::atomic<double> progress_{0.0};
};

}  // namespace sonora
