// SPDX-License-Identifier: GPL-3.0-or-later
//
// A new session starts with no tracks, Master only (session.empty_default,
// owner 2026-11-15). The engine still builds its record slots when the
// session is constructed, so the audio thread runs with an empty document,
// and a track made afterwards records into its slot without the callback
// allocating anything.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "sonora/closed_take.h"
#include "sonora/model/replication.h"
#include "sonora/session.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

namespace fs = std::filesystem;

void feed(sonora::Session& s, uint32_t nframes) {
    static const float block[256] = {0.25f};
    const float* inputs[2] = {block, block};
    sonora::backend::AudioBlock b{};
    b.inputs = inputs;
    b.input_count = 2;
    b.nframes = nframes;
    s.process(b);
}

int an_empty_session_runs_then_gains_a_track_that_records() {
    const fs::path dir = fs::temp_directory_path() / "sonora_test_empty_session";
    fs::remove_all(dir);
    sonora::SessionConfig cfg;
    cfg.dir = dir.string();
    cfg.track_count = 2;   // record slots, one per capture channel
    cfg.ring_seconds = 0.05;
    sonora::Session s(cfg);
    CHECK(s.create_dirs());

    sonora::model::Document document(sonora::engine_document(s, 0));
    CHECK(document.current().edit->tracks.empty());
    // The asked-for form still makes one track per slot.
    CHECK(sonora::engine_document(s).edit->tracks.size() == 2);

    for (int i = 0; i < 8; ++i) feed(s, 64);

    // Track > New, as the control server applies it.
    const sonora::model::Snapshot& now = document.current();
    sonora::model::AddTrack add;
    add.track = now.next_id;
    add.playlist = now.next_id + 1;
    add.name = "Audio 1";
    add.playlist_name = "Audio 1.01";
    add.channels = 1;
    add.mix.input.assign(1, 0);
    sonora::model::ReplicationUpdate update;
    std::string error;
    CHECK(document.apply(sonora::model::Operation{add}, update, error));
    CHECK(document.current().edit->tracks.size() == 1);

    s.tracks()[0]->set_rec_armed(true);
    s.disk().start();
    CHECK(s.start_recording(s.next_free_take()));
    for (int i = 0; i < 8; ++i) feed(s, 64);
    CHECK(s.stop());
    std::vector<sonora::Session::ClosedTake> closed;
    for (int i = 0; i < 2000 && closed.empty(); ++i) {
        closed = s.closed_takes();
        if (closed.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(closed.size() == 1);
    const sonora::TakeAdded added = sonora::add_closed_take(document, s, closed[0]);
    CHECK(added.refused.empty());
    CHECK(!added.updates.empty());
    CHECK(document.current().sources->sources.size() == 1);
    CHECK(document.current().sources->sources[0].recorded_on_track == add.track);
    fs::remove_all(dir);
    return 0;
}

}  // namespace

int main() {
    if (an_empty_session_runs_then_gains_a_track_that_records() != 0) return 1;
    std::printf("empty session: ok\n");
    return 0;
}
