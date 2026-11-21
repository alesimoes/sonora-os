// SPDX-License-Identifier: GPL-3.0-or-later
#include "bounce_render.h"

#include <algorithm>
#include <chrono>
#include <thread>
#include <vector>

#include "sonora/playback_controller.h"
#include "sonora/session.h"

namespace sonora::bounce_detail {

namespace {

constexpr uint32_t kBlock = 512;
constexpr uint32_t kRewindBlocks = 2;      // lead-in after a seek, discarded

}  // namespace

bool render_offline(const model::Snapshot& snapshot, const std::string& session_dir,
                    const RangePlan& range, const BounceHooks& hooks, OfflineTarget& target,
                    std::string& error) {
    const uint64_t start = range.start;
    const uint64_t end = range.end;
    SessionConfig cfg;
    cfg.name = snapshot.settings.name;
    cfg.dir = session_dir;
    cfg.sample_rate = snapshot.settings.sample_rate;
    cfg.track_count = std::max<int>(1, static_cast<int>(snapshot.edit->tracks.size()));
    uint16_t channels = 1;
    for (const auto& t : snapshot.edit->tracks) channels = std::max(channels, t->channels);
    cfg.channels_per_track = channels;
    cfg.ring_seconds = 0.1;   // it never records
    Session session(cfg);
    // The reader thread serves the blocks this thread plays.
    session.reader().start();
    PlaybackController ctl(session);

    std::string why;
    if (!ctl.show(snapshot, why)) {
        error = "cannot play the session to bounce it: " + why;
        return false;
    }
    if (!ctl.settle(30.0)) {
        error = "the session's audio did not become ready to bounce";
        return false;
    }
    ctl.apply_mix(snapshot);

    const auto fail = [&](const std::string& because) {
        ctl.stop();
        session.stop_playback();
        ctl.after_deactivate();
        error = because;
        return false;
    };

    // Rolls from a little before `to`: the first blocks after a locate
    // ramp, and are heard by nobody.
    const auto seek = [&](uint64_t to) {
        ctl.stop();
        const uint64_t from = to > uint64_t{kRewindBlocks} * kBlock
                                  ? to - uint64_t{kRewindBlocks} * kBlock
                                  : 0;
        std::string e;
        if (!ctl.locate(from, e)) return e;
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

    // Fader and pan glide to the mix over a few blocks; let them arrive while
    // the transport is stopped, so the first rolled frame is the settled mix.
    for (int i = 0; i < 8; ++i) session.process(block);

    // The warm-up from roll_from is played and dropped (ADR-0302): the
    // file's first frame is `start`.
    uint64_t pos = range.roll_from;
    int retries = 0;
    int idle = 0;
    why = seek(pos);
    if (!why.empty()) return fail(why);
    while (pos < end) {
        if (hooks.cancel != nullptr && hooks.cancel->load(std::memory_order_relaxed)) {
            return fail("bounce was cancelled");
        }
        ctl.pump();
        const bool rolling = session.transport().state() != TransportState::Stopped;
        const uint64_t misses = session.playback_misses();
        block.frame_time += kBlock;
        session.process(block);
        if (!rolling) {
            if (++idle > 5000) return fail("the session never started to play");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        idle = 0;
        const uint64_t after = session.transport().playhead();
        const uint64_t at = after >= kBlock ? after - kBlock : 0;
        if (session.playback_misses() != misses || at > pos) {
            // The reader was behind: those frames are not the mix. Wait a
            // moment and play them again.
            if (++retries > 200) return fail("the disk is too slow to bounce this session");
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            why = seek(pos);
            if (!why.empty()) return fail(why);
            continue;
        }
        if (at + kBlock <= pos) continue;   // lead-in
        retries = 0;
        if (pos < start) {
            // Warm-up: played, not kept. The rest of this block may be kept.
            pos = std::min<uint64_t>(at + kBlock, start);
            if (pos < start) continue;
        }
        const std::size_t off = static_cast<std::size_t>(pos - at);
        if (off >= kBlock) continue;
        const std::size_t count =
            static_cast<std::size_t>(std::min<uint64_t>(kBlock - off, end - pos));
        if (!target.add(left.data() + off, right.data() + off, count, why)) return fail(why);
        pos += count;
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
