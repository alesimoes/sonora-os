// SPDX-License-Identifier: GPL-3.0-or-later
//
// transport.playback_start and transport.playback_stop (ADR-0361 section 3),
// the phone's play and stop. transport.play while record-ready starts a
// take, and transport.stop closes one, so the phone may send neither. These
// two never start, end or disarm a take, in every state a take can be in.
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

#include "sonora/playback_controller.h"
#include "sonora/playback_only_commands.h"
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

namespace fs = std::filesystem;

namespace {

using sonora::CommandContext;
using sonora::CommandRegistry;
using sonora::DispatchResult;
using sonora::PlaybackController;
using sonora::Session;
using sonora::TransportState;

struct Dir {
    fs::path path;
    explicit Dir(const char* name) : path(fs::temp_directory_path() / name) {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    ~Dir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

sonora::SessionConfig config(const Dir& dir) {
    sonora::SessionConfig cfg;
    cfg.dir = dir.path.string();
    cfg.track_count = 1;
    cfg.sample_rate = 1000;
    cfg.ring_seconds = 20.0;
    return cfg;
}

void roll_to(Session& s, uint64_t to) {
    float block[64];
    for (float& f : block) f = 0.5f;
    const float* inputs[1] = {block};
    sonora::backend::AudioBlock b{};
    b.inputs = inputs;
    b.input_count = 1;
    b.nframes = 64;
    while (s.transport().playhead() < to) s.process(b);
}

DispatchResult send(CommandRegistry& reg, const char* id, std::string& why) {
    why.clear();
    return reg.dispatch(id, CommandContext{}, why);
}

// Everything a take is, before and after a phone command.
struct TakeLook {
    TransportState state;
    int recording_take;
    int take;
    bool armed;
    bool ready;
    bool requested;
    bool operator==(const TakeLook& o) const {
        return state == o.state && recording_take == o.recording_take && take == o.take &&
               armed == o.armed && ready == o.ready && requested == o.requested;
    }
};

struct Rig {
    Dir dir;
    Session s;
    PlaybackController ctl;
    CommandRegistry reg;
    int take = 1;
    bool quit = false;
    bool ready = false;

    explicit Rig(const char* name) : dir(name), s(config(dir)), ctl(s) {
        s.create_dirs();
        sonora::install_session_commands(reg, s, take, quit, nullptr, &ctl, nullptr, nullptr,
                                         nullptr, &ready);
        s.disk().start();
        s.tracks()[0]->set_rec_armed(true);
    }
    TakeLook look() {
        return {s.transport().state(), s.recording_take(), take,
                s.tracks()[0]->rec_armed(),   ready, ctl.record_requested()};
    }
    // Both refused with words, and the take exactly as it was.
    int both_refused() {
        const TakeLook before = look();
        CHECK(sonora::take_in_progress(s, ctl, ready));
        for (const char* id : {"transport.playback_start", "transport.playback_stop"}) {
            std::string why;
            CHECK(send(reg, id, why) == DispatchResult::Failed);
            CHECK(!why.empty());
            CHECK(look() == before);
        }
        CHECK(!ctl.play_requested());
        return 0;
    }
};

int stopped_plays_and_stops() {
    Rig r("sonora_test_phone_stopped");
    CHECK(!sonora::take_in_progress(r.s, r.ctl, r.ready));
    std::string why;
    CHECK(send(r.reg, "transport.playback_start", why) == DispatchResult::Ok);
    CHECK(r.ctl.play_requested());
    CHECK(send(r.reg, "transport.playback_stop", why) == DispatchResult::Ok);
    CHECK(!r.ctl.play_requested());
    CHECK(r.take == 1 && r.s.recording_take() == 0 && r.s.tracks()[0]->rec_armed());
    return 0;
}

int rolling_start_is_a_no_op() {
    Rig r("sonora_test_phone_rolling");
    r.s.play();
    roll_to(r.s, 640);
    CHECK(r.s.transport().state() == TransportState::Rolling);
    std::string why;
    CHECK(send(r.reg, "transport.playback_start", why) == DispatchResult::Ok);
    CHECK(r.s.transport().state() == TransportState::Rolling);
    CHECK(send(r.reg, "transport.playback_stop", why) == DispatchResult::Ok);
    CHECK(r.take == 1 && r.s.recording_take() == 0 && r.s.tracks()[0]->rec_armed());
    return 0;
}

// The prototype's play became the take here: transport.play while ready.
int record_ready_is_left_alone() {
    Rig r("sonora_test_phone_ready");
    std::string why;
    CHECK(send(r.reg, "transport.record_ready", why) == DispatchResult::Ok && r.ready);
    const TakeLook before = r.look();
    CHECK(send(r.reg, "transport.playback_start", why) == DispatchResult::Failed);
    CHECK(!why.empty());
    CHECK(r.look() == before && !r.ctl.play_requested());
    CHECK(send(r.reg, "transport.playback_stop", why) == DispatchResult::Ok);
    CHECK(r.look() == before);
    return 0;
}

int record_requested_is_refused() {
    Rig r("sonora_test_phone_requested");
    r.ctl.record([](std::string&) { return true; });
    CHECK(r.ctl.record_requested());
    return r.both_refused();
}

int recording_is_refused() {
    Rig r("sonora_test_phone_recording");
    std::string why;
    CHECK(r.s.start_recording(r.take, &why));
    CHECK(r.s.transport().state() == TransportState::Recording);
    if (r.both_refused()) return 1;
    roll_to(r.s, 256);
    return r.both_refused();
}

// Rolling into a take on the fly, as a QuickPunch pass does (ADR-0043).
int punch_on_the_fly_is_refused() {
    Rig r("sonora_test_phone_on_the_fly");
    r.s.play();
    roll_to(r.s, 640);
    std::string why;
    CHECK(r.s.start_recording(r.take, &why));
    return r.both_refused();
}

// A punch in its pre-roll records nothing yet but is a take all the same.
int punch_pre_roll_is_refused() {
    Rig r("sonora_test_phone_pre_roll");
    sonora::PunchRange range;
    range.capture_from = 4000;
    range.capture_to = 6000;
    range.monitor_in = 4000;
    range.monitor_out = 6000;
    std::string why;
    CHECK(r.s.start_punch(r.take, range, &why));
    if (r.both_refused()) return 1;
    roll_to(r.s, 1000);
    return r.both_refused();
}

int loop_record_is_refused() {
    Rig r("sonora_test_phone_loop");
    sonora::LoopRange loop;
    loop.from = 2000;
    loop.to = 6000;
    loop.start = 1000;
    std::string why;
    CHECK(r.s.start_loop(r.take, loop, &why));
    if (r.both_refused()) return 1;
    roll_to(r.s, 3000);
    return r.both_refused();
}

}  // namespace

int main() {
    int failures = 0;
    failures += stopped_plays_and_stops();
    failures += rolling_start_is_a_no_op();
    failures += record_ready_is_left_alone();
    failures += record_requested_is_refused();
    failures += recording_is_refused();
    failures += punch_on_the_fly_is_refused();
    failures += punch_pre_roll_is_refused();
    failures += loop_record_is_refused();
    if (failures != 0) return 1;
    std::printf("playback_only_commands: ok\n");
    return 0;
}
