// SPDX-License-Identifier: GPL-3.0-or-later
#include "bounce_offline_loop.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "bounce_render.h"
#include "sonora/pdc_limits.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"

namespace sonora::bounce_detail {

namespace {

constexpr uint32_t kOfflineBlock = 512;
constexpr uint32_t kRewindBlocks = 2;      // lead-in after a seek, discarded

bool cancelled(const BounceHooks& hooks) {
    return hooks.cancel != nullptr && hooks.cancel->load(std::memory_order_relaxed);
}

}  // namespace

bool render_offline(const model::Snapshot& snapshot, const std::string& session_dir,
                    const RangePlan& range, const BounceHooks& hooks, OfflineTarget& target,
                    std::string& error) {
    const uint64_t start = range.start;
    const uint64_t end = range.end;
    // Declared before the session, so it outlives it: the session calls its
    // runner until it is destroyed.
    std::unique_ptr<OfflineRender> render;
    if (any_active_insert(snapshot)) {
        render = OfflineRender::start(*hooks.inserts, snapshot, session_dir, error);
        if (!render) return false;
    }
    // The live block with inserts, so the plan's PDC is playback's.
    const uint32_t kBlock = render ? render->block_frames() : kOfflineBlock;

    // The file is the range played once, straight through: the live
    // session's Loop Playback would send the private playhead back to the
    // loop start for ever, and the bounce would never reach its end.
    model::Snapshot straight = snapshot;
    straight.settings.transport.loop_playback = false;

    SessionConfig cfg;
    cfg.name = snapshot.settings.name;
    cfg.dir = session_dir;
    cfg.sample_rate = snapshot.settings.sample_rate;
    cfg.track_count = std::max<int>(1, static_cast<int>(snapshot.edit->tracks.size()));
    uint16_t channels = 1;
    for (const auto& t : snapshot.edit->tracks) channels = std::max(channels, t->channels);
    cfg.channels_per_track = channels;
    cfg.ring_seconds = 0.1;   // it never records
    cfg.playback.max_block_frames = std::max(cfg.playback.max_block_frames, kBlock);
    // Sized as the live engine is, so the bounce aligns what the operator heard.
    const PdcLimits pdc = pdc_limits(cfg.sample_rate, static_cast<uint32_t>(cfg.track_count),
                                     cfg.playback.max_buses);
    cfg.playback.max_delay_frames = pdc.max_delay_frames;
    cfg.playback.max_delayed_edges = pdc.max_delayed_edges;
    cfg.playback.declick_frames = hooks.declick_frames;
    Session session(cfg, render ? &render->runner() : nullptr);
    // The reader thread serves the blocks this thread plays.
    session.reader().start();
    PlaybackController ctl(session);
    if (render) {
        const RenderHosting& hosting = render->hosting();
        ctl.set_chain_resolver([&hosting](const model::TrackEdit& t, uint32_t e, ChainBinding& b) {
            hosting.resolve(t, e, b);
        });
        ctl.set_lane_resolver([&hosting](const model::TrackEdit& t, model::Id insert, const std::string& key,
                                         LaneTarget& lane) { return hosting.resolve_lane(t, insert, key, lane); });
    }

    std::string why;
    if (!ctl.show(straight, why)) {
        error = "cannot play the session to bounce it: " + why;
        return false;
    }
    if (!ctl.settle(30.0, hooks.cancel)) {
        error = cancelled(hooks) ? "bounce was cancelled"
                                 : "the session's audio did not become ready to bounce";
        return false;
    }
    ctl.apply_mix(straight);

    // Opened only now, after every host and the window are ready: a render
    // that cannot start leaves nothing.
    if (!target.open(error)) return false;
    const auto fail = [&](const std::string& because) {
        target.abandon();
        ctl.stop();
        session.stop_playback();
        ctl.after_deactivate();
        error = because;
        return false;
    };

    // With inserts the file's frame p leaves the master `lead` frames after
    // the playhead passed p: the plan delays every path to the slowest
    // chain (PDC). The roll starts that much earlier, so the first kept
    // frame is compensated (ADR-0305).
    const int64_t lead = render ? int64_t{ctl.playing_report().compensation_frames} : 0;

    // Rolls from a little before `to`: the first blocks after a locate
    // ramp, and are heard by nobody.
    const auto seek = [&](uint64_t to) {
        ctl.stop();
        const int64_t from = int64_t(to) - lead - int64_t{kRewindBlocks} * kBlock;
        std::string e;
        if (!ctl.locate(from > 0 ? uint64_t(from) : 0, e)) return e;
        // The locate lands, and the roll starts, only at the blocks the loop
        // below plays; settle() would wait for them here.
        ctl.play();
        return std::string();
    };

    std::vector<float> left(kBlock), right(kBlock);
    float* outs[2] = {left.data(), right.data()};
    backend::AudioBlock block{};
    block.outputs = outs;
    block.output_count = 2;
    block.nframes = kBlock;
    // One callback; with inserts, every host has returned what it was given
    // before it and the runner found nothing wrong in it.
    const auto play = [&](std::string& e) {
        if (render && !render->before_block(e)) return false;
        session.process(block);
        return !render || render->after_block(e);
    };

    // Fader and pan glide to the mix over a few blocks; let them arrive while
    // the transport is stopped, so the first rolled frame is the settled mix.
    for (int i = 0; i < 8; ++i) {
        if (!play(why)) return fail(why);
    }

    // With inserts no block may be played twice (a plug-in would hear it
    // twice), so the reader is never let behind: every half window the
    // render waits for the window at the playhead instead of retrying.
    const uint64_t pace_blocks =
        std::max<uint64_t>(1, uint64_t(cfg.playback.window_seconds * cfg.sample_rate / 2.0) / kBlock);
    uint64_t rolled = 0;
    // Bounded in reader passes, not time: every turn the reader takes is a
    // turn it could have read in.
    constexpr uint32_t kWindowPasses = 30000;
    const auto paced = [&]() { return ctl.wait_window_idle(kWindowPasses, hooks.cancel); };

    // The warm-up from roll_from is played and dropped (ADR-0302): the
    // file's first frame is `start`.
    uint64_t pos = range.roll_from;
    int retries = 0;
    int idle = 0;
    // Lead-in and rewind blocks, plus a wide margin for the first ramp.
    RollWatch watch(kRewindBlocks + uint64_t(lead) / kBlock + 64);
    const auto stalled = [&]() {
        return fail("offline bounce stopped: the render stopped advancing at frame " +
                    std::to_string(pos) + "; nothing was kept");
    };
    why = seek(pos);
    if (!why.empty()) return fail(why);
    while (pos < end) {
        if (cancelled(hooks)) {
            return fail("bounce was cancelled");
        }
        ctl.pump();
        const bool rolling = session.transport().state() != TransportState::Stopped;
        if (render && rolling && rolled++ % pace_blocks == 0) {
            const auto waited = paced();
            // A cancel ends the wait: stop before another block is played.
            if (waited == PlaybackController::WindowWait::Cancelled || cancelled(hooks)) {
                return fail("bounce was cancelled");
            }
            if (waited == PlaybackController::WindowWait::PoolFull) {
                const auto& reader = session.reader();
                return fail("offline bounce stopped at frame " + std::to_string(pos) +
                            ": the audio playing there needs more than the playback cache holds (" +
                            std::to_string(reader.pool_chunks()) + " chunks of " +
                            std::to_string(reader.chunk_frames()) + " frames); nothing was kept");
            }
            if (waited != PlaybackController::WindowWait::Resident) {
                return fail("the disk is too slow to bounce this session");
            }
        }
        const uint64_t misses = session.playback_misses();
        block.frame_time += kBlock;
        if (!play(why)) return fail(why);
        if (!rolling) {
            if (++idle > 5000) return fail("the session never started to play");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        idle = 0;
        const int64_t after = int64_t(session.transport().playhead());
        // The timeline frame of the block's first sample.
        const int64_t at = after - int64_t{kBlock} - lead;
        if (session.playback_misses() != misses || at > int64_t(pos)) {
            if (render) {
                return fail("offline bounce stopped: the disk could not keep up and a block reached the "
                            "plug-ins incomplete; nothing was kept");
            }
            // The reader was behind: those frames are not the mix. Wait a
            // moment and play them again.
            if (++retries > 200) return fail("the disk is too slow to bounce this session");
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            why = seek(pos);
            if (!why.empty()) return fail(why);
            watch.kept();
            continue;
        }
        if (at + int64_t{kBlock} <= int64_t(pos)) {   // lead-in
            if (!watch.idle()) return stalled();
            continue;
        }
        retries = 0;
        if (pos < start) {
            // Warm-up: played, not kept. The rest of this block may be kept.
            pos = uint64_t(std::min<int64_t>(at + int64_t{kBlock}, int64_t(start)));
            watch.kept();
            if (pos < start) continue;
        }
        const std::size_t off = static_cast<std::size_t>(int64_t(pos) - at);
        if (off >= kBlock) {
            if (!watch.idle()) return stalled();
            continue;
        }
        const std::size_t count =
            static_cast<std::size_t>(std::min<uint64_t>(kBlock - off, end - pos));
        if (!target.add(left.data() + off, right.data() + off, count, why)) return fail(why);
        pos += count;
        watch.kept();
        if (hooks.progress) {
            hooks.progress(static_cast<double>(pos - start) / static_cast<double>(end - start));
        }
    }
    ctl.stop();
    session.stop_playback();
    ctl.after_deactivate();
    return true;
}

}  // namespace sonora::bounce_detail
