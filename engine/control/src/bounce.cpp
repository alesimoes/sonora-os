// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/bounce.h"

#include <algorithm>
#include <chrono>
#include <thread>
#include <vector>

#include "bounce_range.h"
#include "bounce_render.h"
#include "bounce_sink.h"
#include "sonora/bounce_lossy.h"
#include "sonora/bounce_offline_inserts.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"

namespace sonora {

using bounce_detail::OfflineRender;
using bounce_detail::plan_range;
using bounce_detail::RangePlan;
using bounce_detail::Sink;
using bounce_detail::stem_of;

namespace {

constexpr uint32_t kOfflineBlock = 512;
constexpr uint32_t kRewindBlocks = 2;      // lead-in after a seek, discarded

const model::Playlist* active_playlist(const model::TrackEdit& t) {
    for (const auto& p : t.playlists) {
        if (p->id == t.active_playlist) return p.get();
    }
    return nullptr;
}

}  // namespace

model::Frames bounce_extent(const model::Snapshot& snapshot) {
    model::Frames end = 0;
    for (const auto& t : snapshot.edit->tracks) {
        if (t->kind != model::TrackKind::Audio) continue;
        const model::Playlist* pl = active_playlist(*t);
        if (pl == nullptr) continue;
        for (const model::Region& r : pl->regions) end = std::max(end, r.end());
    }
    return end;
}

bool bounce_check(const model::Snapshot& snapshot, const api::BounceOptions& opts,
                  std::string& error, const OfflineInsertsEnv* inserts) {
    RangePlan range;
    if (!plan_range(snapshot, opts, range, error)) return false;
    if (opts.format == api::BounceFormat::Float32 &&
        (opts.file == api::BounceFile::Flac || opts.file == api::BounceFile::Aiff)) {
        error = std::string(opts.file == api::BounceFile::Flac ? "FLAC" : "AIFF") +
                " holds 16 or 24 bits, not 32-bit float";
        return false;
    }
    error = bounce_lossy_problem(opts);
    if (!error.empty()) return false;
    if (opts.mode == api::BounceMode::Offline) {
        error = offline_inserts_problem(snapshot, inserts);
        if (!error.empty()) return false;
    }
    return true;
}

bool bounce_offline(const model::Snapshot& snapshot, const std::string& session_dir,
                    const api::BounceOptions& opts, const BounceHooks& hooks, BounceResult& out,
                    std::string& error) {
    out = BounceResult{};
    RangePlan range;
    if (!plan_range(snapshot, opts, range, error)) return false;
    const uint64_t start = range.start;
    const uint64_t end = range.end;
    // `opts.mode` is ignored here, so the insert refusal is not bounce_check's.
    error = offline_inserts_problem(snapshot, hooks.inserts);
    if (!error.empty()) return false;
    // Declared before the session, so it outlives it: the session calls its
    // runner until it is destroyed.
    std::unique_ptr<OfflineRender> render;
    if (any_active_insert(snapshot)) {
        render = OfflineRender::start(*hooks.inserts, snapshot, session_dir, error);
        if (!render) return false;
    }
    // The live block with inserts, so the plan's PDC is playback's.
    const uint32_t kBlock = render ? render->block_frames() : kOfflineBlock;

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
                                         LaneTarget& target) { return hosting.resolve_lane(t, insert, key, target); });
    }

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

    Sink sink;
    if (!sink.open(session_dir, stem_of(snapshot, opts), cfg.sample_rate, opts, start,
                   "Bounce of " + snapshot.settings.name, error)) {
        return false;
    }
    const auto fail = [&](const std::string& because) {
        sink.abandon();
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

    // Rolls from a little before `target`: the first blocks after a locate
    // ramp, and are heard by nobody.
    const auto seek = [&](uint64_t target) {
        ctl.stop();
        const int64_t from = int64_t(target) - lead - int64_t{kRewindBlocks} * kBlock;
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
    const auto paced = [&]() {
        const uint64_t gen = ctl.request_window();
        for (int i = 0; i < 30000 && !ctl.window_resident(gen); ++i) {
            ctl.pump();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return ctl.window_resident(gen);
    };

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
        if (render && rolling && rolled++ % pace_blocks == 0 && !paced()) {
            return fail("the disk is too slow to bounce this session");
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
            continue;
        }
        if (at + int64_t{kBlock} <= int64_t(pos)) continue;   // lead-in
        retries = 0;
        if (pos < start) {
            // Warm-up: played, not kept. The rest of this block may be kept.
            pos = uint64_t(std::min<int64_t>(at + int64_t{kBlock}, int64_t(start)));
            if (pos < start) continue;
        }
        const std::size_t off = static_cast<std::size_t>(int64_t(pos) - at);
        if (off >= kBlock) continue;
        const std::size_t count =
            static_cast<std::size_t>(std::min<uint64_t>(kBlock - off, end - pos));
        if (!sink.add(left.data() + off, right.data() + off, count, why)) return fail(why);
        pos += count;
        if (hooks.progress) {
            hooks.progress(static_cast<double>(pos - start) / static_cast<double>(end - start));
        }
    }
    ctl.stop();
    session.stop_playback();
    ctl.after_deactivate();
    return sink.finish(opts, out, error);
}

}  // namespace sonora
