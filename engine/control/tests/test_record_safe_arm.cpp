// SPDX-License-Identifier: GPL-3.0-or-later
//
// Record Safe (ADR-0245) on the engine's arm commands, all on the control
// thread: track.toggle_arm refuses a safe track by name, track.arm_all passes
// it by and refuses only when no track is left to arm, a group press leaves a
// safe peer alone, and a track made safe while armed loses the arm once no
// take runs.
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "sonora/closed_take.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/playback_controller.h"
#include "sonora/process_callback.h"
#include "sonora/session.h"
#include "sonora/session_commands.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

#define CHECK_APPLY(history, op)                                              \
    do {                                                                      \
        std::string check_apply_error_;                                       \
        if (!(history).apply((op), check_apply_error_)) {                     \
            std::fprintf(stderr, "FAIL %s:%d: apply refused: %s\n", __FILE__, \
                         __LINE__, check_apply_error_.c_str());               \
            return 1;                                                         \
        }                                                                     \
    } while (0)

namespace {

using namespace sonora::model;
using sonora::DispatchResult;
using sonora::PlaybackController;
using sonora::Session;

const std::string kDir = "test_record_safe_arm_session";

AddTrack track_op(Id track, Id playlist, const std::string& name) {
    AddTrack op;
    op.track = track;
    op.playlist = playlist;
    op.name = name;
    op.playlist_name = name + ".01";
    op.mix.input.push_back(0);
    return op;
}

std::unique_ptr<Session> make_session(int tracks) {
    sonora::SessionConfig cfg;
    cfg.dir = kDir;
    cfg.track_count = tracks;
    cfg.ring_seconds = 0.1;
    cfg.playback.chunk_frames = 256;
    cfg.playback.window_seconds = 0.02;
    cfg.playback.pool_chunks = 128;
    cfg.playback.max_block_frames = 256;
    cfg.playback.max_segments = 64;
    auto s = std::make_unique<Session>(cfg);
    s->create_dirs();
    return s;
}

// Vox (100), Gtr (102) and Bass (104), all audio.
struct Rig {
    std::unique_ptr<Session> session = make_session(3);
    History h{new_session(SessionSettings{})};
    sonora::CommandRegistry reg;
    int take = 1;
    bool quit = false;
    std::vector<std::size_t> peers;
};

int build(Rig& r) {
    CHECK_APPLY(r.h, track_op(100, 101, "Vox"));
    CHECK_APPLY(r.h, track_op(102, 103, "Gtr"));
    CHECK_APPLY(r.h, track_op(104, 105, "Bass"));
    sonora::install_session_commands(
        r.reg, *r.session, r.take, r.quit, nullptr, nullptr, nullptr,
        [&r](std::size_t engine_track, std::string& why) {
            return sonora::may_arm_track(r.h.current(), engine_track, why);
        },
        nullptr, nullptr, [&r](std::size_t) { return r.peers; });
    return 0;
}

int set_safe(Rig& r, Id track, bool safe) {
    TrackMix m = *r.h.current().mix.find(track);
    m.record_safe = safe;
    CHECK_APPLY(r.h, SetMix{m});
    return 0;
}

bool armed(Rig& r, std::size_t i) { return r.session->tracks()[i]->rec_armed(); }

DispatchResult toggle(Rig& r, int target, std::string& why) {
    sonora::CommandContext ctx;
    ctx.target = target;
    return r.reg.dispatch("track.toggle_arm", ctx, why);
}

int test_toggle_arm_refuses_a_safe_track() {
    Rig r;
    if (build(r) != 0 || set_safe(r, 100, true) != 0) return 1;
    std::string why;
    CHECK(toggle(r, 0, why) == DispatchResult::Failed);
    CHECK(why.find("\"Vox\" is record-safe") != std::string::npos);
    CHECK(!armed(r, 0));
    CHECK(toggle(r, 1, why) == DispatchResult::Ok && armed(r, 1));
    // Safe off, it arms again.
    if (set_safe(r, 100, false) != 0) return 1;
    CHECK(toggle(r, 0, why) == DispatchResult::Ok && armed(r, 0));
    return 0;
}

int test_arm_all_passes_a_safe_track_by() {
    Rig r;
    if (build(r) != 0 || set_safe(r, 102, true) != 0) return 1;
    CHECK(r.reg.dispatch("track.arm_all") == DispatchResult::Ok);
    CHECK(armed(r, 0) && !armed(r, 1) && armed(r, 2));
    CHECK(r.reg.dispatch("track.disarm_all") == DispatchResult::Ok);
    // Every track safe: an Ok that armed nothing would read as a dead key.
    if (set_safe(r, 100, true) != 0 || set_safe(r, 104, true) != 0) return 1;
    sonora::CommandContext none;
    std::string why;
    CHECK(r.reg.dispatch("track.arm_all", none, why) == DispatchResult::Failed);
    CHECK(why.find("no track can be armed") != std::string::npos &&
          why.find("is record-safe") != std::string::npos);
    CHECK(!armed(r, 0) && !armed(r, 1) && !armed(r, 2));
    return 0;
}

int test_group_press_leaves_a_safe_peer() {
    Rig r;
    if (build(r) != 0 || set_safe(r, 100, true) != 0) return 1;
    r.peers = {0, 2};
    std::string why;
    CHECK(toggle(r, 1, why) == DispatchResult::Ok);
    CHECK(!armed(r, 0) && armed(r, 1) && armed(r, 2));
    return 0;
}

int test_made_safe_while_armed_is_disarmed() {
    Rig r;
    if (build(r) != 0) return 1;
    PlaybackController ctl(*r.session);
    ctl.apply_mix(r.h.current());
    CHECK(r.reg.dispatch("track.arm_all") == DispatchResult::Ok);
    CHECK(armed(r, 0) && armed(r, 1) && armed(r, 2));
    if (set_safe(r, 102, true) != 0) return 1;
    ctl.apply_mix(r.h.current());
    CHECK(armed(r, 0) && !armed(r, 1) && armed(r, 2));
    return 0;
}

// Review of #824 (B1): a track made safe during a take kept its arm after
// Stop, since nothing judged the arms again when the take ended, and
// recorded in the next take. The arm stays while the take runs (arming is
// fixed for it) and goes once the transport has left Recording.
int test_made_safe_during_a_take_is_disarmed_at_stop() {
    Rig r;
    if (build(r) != 0) return 1;
    Session& s = *r.session;
    PlaybackController ctl(s);
    ctl.apply_mix(r.h.current());
    CHECK(r.reg.dispatch("track.arm_all") == DispatchResult::Ok);
    std::string error;
    s.disk().start();
    CHECK(s.start_recording(s.next_free_take(), &error));
    std::vector<float> l(64), rr(64);
    float* outs[2] = {l.data(), rr.data()};
    sonora::backend::AudioBlock b{};
    b.outputs = outs;
    b.output_count = 2;
    b.nframes = 64;
    s.process(b);
    CHECK(s.transport().state() == sonora::TransportState::Recording);
    ctl.follow_take_end(r.h.current());

    if (set_safe(r, 102, true) != 0) return 1;
    ctl.apply_mix(r.h.current());
    ctl.follow_take_end(r.h.current());
    CHECK(armed(r, 0) && armed(r, 1) && armed(r, 2));

    CHECK(s.stop(&error));
    s.process(b);
    CHECK(s.transport().state() != sonora::TransportState::Recording);
    ctl.follow_take_end(r.h.current());
    CHECK(armed(r, 0) && !armed(r, 1) && armed(r, 2));
    return 0;
}

}  // namespace

int main() {
    std::filesystem::remove_all(kDir);
    std::filesystem::create_directories(kDir + "/Audio Files");
    int failed = 0;
    failed += test_toggle_arm_refuses_a_safe_track();
    failed += test_arm_all_passes_a_safe_track_by();
    failed += test_group_press_leaves_a_safe_peer();
    failed += test_made_safe_while_armed_is_disarmed();
    failed += test_made_safe_during_a_take_is_disarmed_at_stop();
    std::filesystem::remove_all(kDir);
    if (failed != 0) {
        std::fprintf(stderr, "record_safe_arm: %d failed\n", failed);
        return 1;
    }
    std::puts("record_safe_arm: ok");
    return 0;
}
