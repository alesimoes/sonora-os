// SPDX-License-Identifier: GPL-3.0-or-later
//
// Record-ready survives a locate (ADR-0009, update of 2026-12-03). As in
// Pro Tools: arm a track, press Record (it blinks), click where the take
// should start, press Play, and it records from there. A locate used to
// take record-ready back, so the Play after the click only played (the
// owner's report, 2026-12-03). Stop still takes it back.
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"
#include "sonora/session_commands.h"
#include "sonora/wav_writer.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using namespace sonora::model;
using sonora::DispatchResult;
using sonora::PlaybackController;
using sonora::Session;
using sonora::TransportState;

constexpr uint32_t kChunk = 256;
const std::string kDir = "test_record_ready_locate_session";

bool write_source(Id id, int64_t frames) {
    const std::string path = kDir + "/Audio Files/src_" + std::to_string(id) + ".wav";
    std::remove(path.c_str());
    sonora::WavWriter w;
    if (!w.open(path, 48000, 1, sonora::WavWriter::Format::Float32, 0)) return false;
    std::vector<float> buf(static_cast<std::size_t>(frames), 0.25f);
    return w.write(buf.data(), buf.size()) && w.close();
}

std::unique_ptr<Session> make_session() {
    sonora::SessionConfig cfg;
    cfg.dir = kDir;
    cfg.track_count = 2;
    cfg.ring_seconds = 0.1;
    cfg.playback.chunk_frames = kChunk;
    cfg.playback.window_seconds = 0.02;
    cfg.playback.pool_chunks = 128;
    cfg.playback.max_block_frames = 256;
    cfg.playback.max_segments = 64;
    auto s = std::make_unique<Session>(cfg);
    s->create_dirs();
    return s;
}

bool build(History& h) {
    std::string e;
    AddSource src;
    src.source.id = 1;
    src.source.path = "Audio Files/src_1.wav";
    src.source.length = 40 * kChunk;
    src.source.format = AudioFormat::Float32;
    src.source.kind = SourceKind::Imported;
    AddTrack a;
    a.track = 100;
    a.playlist = 101;
    a.name = "A";
    a.playlist_name = "A.01";
    a.mix.input.push_back(0);
    AddTrack b = a;
    b.track = 102;
    b.playlist = 103;
    b.name = "B";
    b.playlist_name = "B.01";
    Region r;
    r.id = 210;
    r.name = "r";
    r.length = 40 * kChunk;
    r.channels.push_back({1, 0});
    return h.apply(src, e) && h.apply(a, e) && h.apply(b, e) && h.apply(PlaceRegion{101, r, 0}, e);
}

DispatchResult locate(sonora::CommandRegistry& reg, uint64_t frame) {
    sonora::CommandContext ctx;
    ctx.argument = std::to_string(frame);
    std::string why;
    return reg.dispatch("transport.locate", ctx, why);
}

int test_ready_survives_locate_and_play_records() {
    auto session = make_session();
    Session& s = *session;
    CHECK(write_source(1, 40 * kChunk));
    History h(new_session(SessionSettings{}));
    CHECK(build(h));
    PlaybackController ctl(s);
    std::string error;
    ctl.apply_mix(h.current());
    CHECK(ctl.show(h.current(), error));
    CHECK(ctl.settle(2.0));
    sonora::CommandRegistry reg;
    int take = 1;
    bool quit = false;
    bool ready = false;
    sonora::install_session_commands(reg, s, take, quit, nullptr, &ctl, nullptr, nullptr, nullptr, &ready);
    s.tracks()[1]->set_rec_armed(true);

    CHECK(reg.dispatch("transport.record_ready") == DispatchResult::Ok);
    CHECK(ready);
    // The operator clicks where the take should start, then back to zero.
    CHECK(locate(reg, 3000) == DispatchResult::Ok);
    CHECK(ready);
    CHECK(reg.dispatch("transport.return_to_zero") == DispatchResult::Ok);
    CHECK(ready);
    CHECK(locate(reg, 2000) == DispatchResult::Ok);
    CHECK(ready);
    // Play takes it: a take is asked for, not a roll.
    std::string why;
    CHECK(reg.dispatch("transport.play", sonora::CommandContext{}, why) == DispatchResult::Ok);
    CHECK(!ready);
    CHECK(ctl.record_requested());
    return 0;
}

// Stop still cancels it, as in Pro Tools.
int test_stop_still_cancels_ready() {
    auto session = make_session();
    Session& s = *session;
    CHECK(write_source(1, 40 * kChunk));
    History h(new_session(SessionSettings{}));
    CHECK(build(h));
    PlaybackController ctl(s);
    std::string error;
    ctl.apply_mix(h.current());
    CHECK(ctl.show(h.current(), error));
    CHECK(ctl.settle(2.0));
    sonora::CommandRegistry reg;
    int take = 1;
    bool quit = false;
    bool ready = false;
    sonora::install_session_commands(reg, s, take, quit, nullptr, &ctl, nullptr, nullptr, nullptr, &ready);
    s.tracks()[1]->set_rec_armed(true);
    CHECK(reg.dispatch("transport.record_ready") == DispatchResult::Ok && ready);
    CHECK(reg.dispatch("transport.stop") == DispatchResult::Ok);
    CHECK(!ready);
    std::string why;
    CHECK(reg.dispatch("transport.play", sonora::CommandContext{}, why) == DispatchResult::Ok);
    CHECK(!ctl.record_requested());
    return 0;
}

}  // namespace

int main() {
    if (test_ready_survives_locate_and_play_records()) return 1;
    if (test_stop_still_cancels_ready()) return 1;
    std::printf("record_ready_locate: ok\n");
    return 0;
}
