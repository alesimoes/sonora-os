// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/bounce.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#include "bounce_range.h"
#include "bounce_sink.h"
#include "sonora/master_tap.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"

namespace sonora {

using bounce_detail::plan_range;
using bounce_detail::RangePlan;
using bounce_detail::Sink;
using bounce_detail::stem_of;

struct RealTimeBounce::Run {
    Sink sink;
    api::BounceOptions opts;
    uint64_t start = 0;
    uint64_t total = 0;
    // The plan's delay compensation when the roll started (ADR-0384): the
    // master at playhead p holds the timeline's p - lead.
    uint32_t lead = 0;
    // The warm-up the tap holds back, which the worker sees as no audio.
    double warmup_seconds = 0.0;
    BounceResult result;
    std::string error;
    bool cancelled = false;
    std::string session_dir;
};

RealTimeBounce::RealTimeBounce(Session& session, PlaybackController& playback,
                               BounceDropoutSources sources)
    : session_(session), playback_(playback), dropouts_(std::move(sources)) {}

RealTimeBounce::~RealTimeBounce() {
    if (worker_.joinable()) {
        cancel_.store(true);
        worker_.join();
        release_tap();
        if (run_) run_->sink.abandon();
    }
}

bool RealTimeBounce::start(const model::Snapshot& snapshot, const std::string& session_dir,
                           const api::BounceOptions& opts, std::string& error) {
    if (running() || run_ != nullptr) {
        error = "a bounce is already running";
        return false;
    }
    if (session_.recording_take() != 0 || session_.takes_closing()) {
        error = "stop recording before bouncing";
        return false;
    }
    if (session_.transport().state() != TransportState::Stopped) {
        error = "stop the transport before bouncing";
        return false;
    }
    RangePlan range;
    if (!plan_range(snapshot, opts, range, error)) return false;
    const uint64_t start = range.start;
    const uint64_t end = range.end;

    auto run = std::make_unique<Run>();
    run->opts = opts;
    run->session_dir = session_dir;
    run->start = start;
    run->total = end - start;
    const uint32_t rate = session_.config().sample_rate;
    run->warmup_seconds =
        rate != 0 ? static_cast<double>(start - range.roll_from) / static_cast<double>(rate) : 0.0;
    if (!run->sink.open(session_dir, stem_of(snapshot, opts), rate, opts, start,
                        "Bounce of " + snapshot.settings.name, error)) {
        return false;
    }
    // ADR-0302: the roll starts at the warm-up so plug-ins and automation
    // are settled at `start`; the tap keeps frames from `start` only.
    if (!playback_.locate(range.roll_from, error) || !playback_.settle(30.0)) {
        if (error.empty()) error = "the disk did not serve the start of the range in time";
        run->sink.abandon();
        return false;
    }
    // After the settle: the plan that rolls. ADR-0384: the file's frame
    // start leaves the master at playhead start + lead, and its last frame
    // at end + lead - 1, as offline renders it (ADR-0305).
    const uint32_t lead = playback_.playing_report().compensation_frames;
    if (end > UINT64_MAX - lead) {
        error = "the range ends past the last frame the engine can roll to";
        run->sink.abandon();
        return false;
    }
    run->lead = lead;
    // After the locate: what the settle cost is not the bounce's.
    dropouts_.begin();
    stopped_for_dropout_ = false;
    lead_changed_ = false;
    run_ = std::move(run);
    tap_ = std::make_unique<MasterTap>(static_cast<std::size_t>(rate) * 2);
    tap_->start_at(start + lead, lead);
    cancel_.store(false);
    finished_.store(false);
    progress_.store(0.0);
    session_.set_master_tap(tap_.get());
    playback_.play();
    // After play(), which clears it.
    session_.set_roll_end(end + lead);
    worker_ = std::thread([this] { work(); });
    return true;
}

namespace {
std::string lost_text(uint64_t frames) {
    return "the bounce lost " + std::to_string(frames) + " frames to a full ring; nothing was kept";
}
}  // namespace

void RealTimeBounce::work() {
    Run& r = *run_;
    constexpr std::size_t kChunk = 4096;
    std::vector<float> buf(kChunk * 2), l(kChunk), rr(kChunk);
    uint64_t done = 0;
    bool seen = false;
    auto last = std::chrono::steady_clock::now();
    const auto fail = [&](const std::string& why) {
        r.error = why;
        r.sink.abandon();
    };
    while (done < r.total) {
        if (cancel_.load(std::memory_order_relaxed)) {
            r.cancelled = true;
            fail("bounce was cancelled");
            finished_.store(true, std::memory_order_release);
            return;
        }
        const std::size_t got = tap_->read(buf.data(), std::min<uint64_t>(kChunk, r.total - done));
        if (got == 0) {
            const auto now = std::chrono::steady_clock::now();
            const auto idle = std::chrono::duration<double>(now - last).count();
            const bool stopped = session_.transport().state() == TransportState::Stopped;
            if ((seen && stopped && idle > 0.3) || (!seen && idle > 10.0 + r.warmup_seconds)) {
                // Frames the full ring dropped never arrive, so a roll that
                // overran it ends here short of the range, not below.
                fail(tap_->lost_frames() != 0 ? lost_text(tap_->lost_frames())
                     : seen                   ? "the transport stopped before the end of the range"
                                              : "the transport never started to roll");
                finished_.store(true, std::memory_order_release);
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            continue;
        }
        seen = true;
        last = std::chrono::steady_clock::now();
        for (std::size_t i = 0; i < got; ++i) {
            l[i] = buf[2 * i];
            rr[i] = buf[2 * i + 1];
        }
        std::string why;
        if (!r.sink.add(l.data(), rr.data(), got, why)) {
            fail(why);
            finished_.store(true, std::memory_order_release);
            return;
        }
        done += got;
        progress_.store(static_cast<double>(done) / static_cast<double>(r.total),
                        std::memory_order_relaxed);
    }
    // ADR-0306: a disk miss no longer discards the file; poll() reports it
    // with the rest. A tap loss leaves the file short, so that still fails.
    if (tap_->lost_frames() != 0) {
        fail(lost_text(tap_->lost_frames()));
    } else {
        std::string why;
        if (!r.sink.finish(r.opts, r.result, why)) r.error = why;
    }
    finished_.store(true, std::memory_order_release);
}

void RealTimeBounce::release_tap() {
    playback_.stop();
    session_.stop_playback();
    session_.set_roll_end(Session::kNoRollEnd);
    session_.set_master_tap(nullptr);
    // A callback already inside push() has finished once the count moves.
    const uint64_t b = session_.plans().blocks();
    for (int i = 0; i < 100 && session_.plans().blocks() == b; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    tap_.reset();
}

void RealTimeBounce::cancel() { cancel_.store(true); }

// ADR-0384: a plan published mid-roll with another compensation shifts
// every frame after it in the file; no re-gating, the bounce fails.
void RealTimeBounce::check_lead() {
    if (!run_ || lead_changed_) return;
    if (playback_.playing_report().compensation_frames == run_->lead) return;
    lead_changed_ = true;
    cancel_.store(true);
}

void RealTimeBounce::sample_dropouts() {
    if (!tap_ || !run_) return;
    dropouts_.sample(tap_->marks(), tap_->reached());
    if (run_->opts.stop_on_dropout && dropouts_.count() != 0 && !stopped_for_dropout_) {
        stopped_for_dropout_ = true;
        cancel_.store(true);
    }
}

void RealTimeBounce::end_report(BounceResult& out, std::string& error) {
    Run& r = *run_;
    const bool written = r.error.empty() && !r.cancelled;
    const std::string file = r.session_dir + "/" + r.result.relative_path;
    if (lead_changed_) {
        if (written) std::remove(file.c_str());
        out = BounceResult{};
        error = "the delay compensation changed during the bounce; nothing was kept";
        return;
    }
    if (stopped_for_dropout_ || (r.opts.stop_on_dropout && dropouts_.count() != 0)) {
        if (written) std::remove(file.c_str());
        std::string text;
        api::bounce_finish(std::string(), std::string(), dropouts_.count(), dropouts_.dropouts(),
                           true, text);
        out = BounceResult{};
        error = text;
        return;
    }
    out = r.result;
    error = r.error;
    if (!written) return;
    out.dropout_count = dropouts_.count();
    out.dropouts = dropouts_.dropouts();
    out.absolute_path = std::filesystem::absolute(file).lexically_normal().string();
}

bool RealTimeBounce::poll(BounceResult& out, std::string& error, bool& cancelled) {
    if (!worker_.joinable()) return false;
    check_lead();
    sample_dropouts();
    if (!finished_.load(std::memory_order_acquire)) return false;
    worker_.join();
    // The last blocks' marks are in the ring until the tap goes.
    sample_dropouts();
    release_tap();
    end_report(out, error);
    cancelled = run_->cancelled && !stopped_for_dropout_ && !lead_changed_;
    run_.reset();
    return true;
}

}  // namespace sonora
