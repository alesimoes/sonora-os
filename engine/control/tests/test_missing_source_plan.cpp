// SPDX-License-Identifier: GPL-3.0-or-later
//
// A missing source plays silence for its clips only (ADR-0301): the plan is
// built, with no segment for a clip whose file is not there, and the report
// lists the file once with the clips and tracks it silences. A file put back
// plays at the next show(); a registered file deleted since is missing too;
// a crossfade partner of a silent clip plays its half alone; the full source
// table stays a refusal; and a plan with a hole plays with no chunk missed.
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "sonora/fade_curve.h"
#include "sonora/missing_source.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"
#include "sonora/wav_writer.h"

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
using sonora::PlaybackController;
using sonora::PlaybackPlan;
using sonora::Session;

constexpr uint32_t kChunk = 256;
constexpr uint32_t kBlock = 64;
const std::string kDir = "test_missing_source_plan_session";

std::string file_of(Id id) { return kDir + "/Audio Files/src_" + std::to_string(id) + ".wav"; }

bool write_source(Id id, int64_t frames) {
    sonora::WavWriter w;
    std::remove(file_of(id).c_str());
    if (!w.open(file_of(id), 48000, 1, sonora::WavWriter::Format::Float32, 0)) return false;
    const std::vector<float> buf(static_cast<std::size_t>(frames), 0.25f);
    return w.write(buf.data(), buf.size()) && w.close();
}

AddSource source_op(Id id, int64_t frames) {
    AddSource op;
    op.source.id = id;
    op.source.path = "Audio Files/src_" + std::to_string(id) + ".wav";
    op.source.length = frames;
    op.source.format = AudioFormat::Float32;
    op.source.kind = SourceKind::Imported;
    return op;
}

AddTrack track_op(Id track, Id playlist, const std::string& name) {
    AddTrack op;
    op.track = track;
    op.playlist = playlist;
    op.name = name;
    op.playlist_name = name + ".01";
    op.mix.input.push_back(0);
    return op;
}

Region region(Id id, Id source, Frames position, Frames length, Frames offset) {
    Region r;
    r.id = id;
    r.name = "r" + std::to_string(id);
    r.position = position;
    r.length = length;
    r.source_offset = offset;
    r.channels.push_back({source, 0});
    return r;
}

std::unique_ptr<Session> make_session(int tracks, uint32_t max_sources = 64) {
    sonora::SessionConfig cfg;
    cfg.dir = kDir;
    cfg.track_count = tracks;
    cfg.ring_seconds = 0.1;
    cfg.playback.chunk_frames = kChunk;
    cfg.playback.window_seconds = 0.02;
    cfg.playback.pool_chunks = 128;
    cfg.playback.max_block_frames = 256;
    cfg.playback.max_segments = 64;
    cfg.playback.max_sources = max_sources;
    auto s = std::make_unique<Session>(cfg);
    s->create_dirs();
    return s;
}

void run_block(Session& s) {
    std::vector<float> l(kBlock), r(kBlock);
    float* outs[2] = {l.data(), r.data()};
    sonora::backend::AudioBlock b{};
    b.outputs = outs;
    b.output_count = 2;
    b.nframes = kBlock;
    s.process(b);
}

// Track A plays source 1, track B source 2, from 0 for 8 chunks each.
bool two_tracks(History& h) {
    std::string e;
    return h.apply(source_op(1, 8 * kChunk), e) && h.apply(source_op(2, 8 * kChunk), e) &&
           h.apply(track_op(100, 101, "A"), e) && h.apply(track_op(102, 103, "B"), e) &&
           h.apply(PlaceRegion{101, region(210, 1, 0, 8 * kChunk, 0), 0}, e) &&
           h.apply(PlaceRegion{103, region(211, 2, 0, 8 * kChunk, 0), 0}, e);
}

int test_missing_source_silences_its_clip_only() {
    auto session = make_session(2);
    CHECK(write_source(2, 8 * kChunk));
    std::remove(file_of(1).c_str());
    History h(new_session(SessionSettings{}));
    CHECK(two_tracks(h));
    PlaybackController ctl(*session);
    std::string error;
    CHECK(ctl.show(h.current(), error));
    const sonora::PlanReport& rep = ctl.last_report();
    CHECK(rep.segments == 1);
    CHECK(rep.missing.size() == 1);
    CHECK(rep.missing[0].source == 1);
    CHECK(rep.missing[0].path == "Audio Files/src_1.wav");
    CHECK(rep.missing[0].reason == "not found");
    CHECK(rep.missing[0].clips == 1);
    CHECK(rep.missing[0].tracks == std::vector<Id>{100});
    CHECK(ctl.settle(2.0));
    const PlaybackPlan& p = *session->plans().current();
    CHECK(p.tracks[0].segment_count == 0);
    CHECK(p.tracks[1].segment_count == 1);

    // Played: the hole is silence, never a missed chunk.
    ctl.play();
    CHECK(ctl.settle(2.0));
    for (int i = 0; i < 16; ++i) run_block(*session);
    std::printf("played over the hole: %llu misses\n",
                static_cast<unsigned long long>(session->playback_misses()));
    CHECK(session->playback_misses() == 0);
    ctl.stop();

    // Put back by hand: the next show() plays it and the set is empty.
    CHECK(write_source(1, 8 * kChunk));
    CHECK(ctl.show(h.current(), error));
    CHECK(ctl.last_report().missing.empty());
    CHECK(ctl.last_report().segments == 2);
    CHECK(ctl.settle(2.0));
    return 0;
}

int test_shared_missing_source_is_one_entry() {
    auto session = make_session(2);
    std::remove(file_of(1).c_str());
    CHECK(write_source(2, 8 * kChunk));
    History h(new_session(SessionSettings{}));
    CHECK(two_tracks(h));
    CHECK_APPLY(h, (PlaceRegion{103, region(212, 1, 8 * kChunk, kChunk, 0), 0}));
    PlaybackController ctl(*session);
    std::string error;
    CHECK(ctl.show(h.current(), error));
    const sonora::PlanReport& rep = ctl.last_report();
    CHECK(rep.missing.size() == 1);
    CHECK(rep.missing[0].clips == 2);
    CHECK((rep.missing[0].tracks == std::vector<Id>{100, 102}));
    CHECK(ctl.settle(2.0));
    return 0;
}

// Region 210 of source 1 at 1000 for 3000, region 211 of missing source 2
// butting it at 4000, a centred 128-frame crossfade between them: 210 keeps
// the crossfade's extent and shape, alone.
int test_crossfade_partner_plays_alone() {
    auto session = make_session(1);
    CHECK(write_source(1, 8000));
    std::remove(file_of(2).c_str());
    History h(new_session(SessionSettings{}));
    CHECK_APPLY(h, source_op(1, 8000));
    CHECK_APPLY(h, source_op(2, 8000));
    CHECK_APPLY(h, track_op(100, 101, "A"));
    CHECK_APPLY(h, (PlaceRegion{101, region(210, 1, 1000, 3000, 500), 0}));
    CHECK_APPLY(h, (PlaceRegion{101, region(211, 2, 4000, 2000, 1000), 0}));
    CHECK_APPLY(h, (SetCrossfade{101, Crossfade{210, 211, 128, Align::Centre, FadeShape::SCurve}}));
    PlaybackController ctl(*session);
    std::string error;
    CHECK(ctl.show(h.current(), error));
    CHECK(ctl.last_report().missing.size() == 1);
    CHECK(ctl.settle(2.0));
    const PlaybackPlan& p = *session->plans().current();
    CHECK(p.segment_count == 1);
    const sonora::PlanSegment& l = p.segments[0];
    CHECK(l.start == 1000);
    CHECK(l.end == 4000 + 64);
    CHECK(l.fade_out_start == 4000 - 64);
    CHECK(l.fade_out_shape == sonora::FadeCurve::SCurve);
    return 0;
}

// Played once, then deleted: its chunks could never be read again, so a plan
// naming it would never be resident and a roll would wait for good.
int test_registered_file_deleted_is_missing() {
    auto session = make_session(2);
    CHECK(write_source(1, 8 * kChunk));
    CHECK(write_source(2, 8 * kChunk));
    History h(new_session(SessionSettings{}));
    CHECK(two_tracks(h));
    PlaybackController ctl(*session);
    std::string error;
    CHECK(ctl.show(h.current(), error));
    CHECK(ctl.last_report().missing.empty());
    CHECK(ctl.settle(2.0));
    std::remove(file_of(1).c_str());
    CHECK(ctl.show(h.current(), error));
    CHECK(ctl.last_report().missing.size() == 1);
    CHECK(ctl.last_report().missing[0].reason == sonora::missing_source::kNotFound);
    CHECK(ctl.settle(2.0));
    ctl.play();
    CHECK(ctl.settle(2.0));
    ctl.stop();
    return 0;
}

int test_full_source_table_is_still_refused() {
    auto session = make_session(2, 1);
    CHECK(write_source(1, 8 * kChunk));
    CHECK(write_source(2, 8 * kChunk));
    History h(new_session(SessionSettings{}));
    CHECK(two_tracks(h));
    PlaybackController ctl(*session);
    std::string error;
    CHECK(!ctl.show(h.current(), error));
    CHECK(error.find("source table is full") != std::string::npos);
    CHECK(!ctl.pending());
    return 0;
}

// A render refuses only what its range reaches (ADR-0301).
int test_render_refusal_by_range() {
    auto session = make_session(2);
    std::remove(file_of(1).c_str());
    CHECK(write_source(2, 8 * kChunk));
    History h(new_session(SessionSettings{}));
    CHECK(two_tracks(h));
    const std::string all = sonora::missing_source::render_refusal(h.current(), kDir, 0, 0, "bounce");
    std::printf("refused: %s\n", all.c_str());
    CHECK(all.find("Audio Files/src_1.wav: not found") != std::string::npos);
    CHECK(sonora::missing_source::render_refusal(h.current(), kDir, 0, 1, "bounce") == all);
    CHECK(sonora::missing_source::render_refusal(h.current(), kDir, 8 * kChunk, 0, "bounce").empty());
    CHECK(write_source(1, 8 * kChunk));
    CHECK(sonora::missing_source::render_refusal(h.current(), kDir, 0, 0, "bounce").empty());
    return 0;
}

}  // namespace

int main() {
    std::filesystem::remove_all(kDir);
    int failed = 0;
    failed += test_missing_source_silences_its_clip_only();
    failed += test_shared_missing_source_is_one_entry();
    failed += test_crossfade_partner_plays_alone();
    failed += test_registered_file_deleted_is_missing();
    failed += test_full_source_table_is_still_refused();
    failed += test_render_refusal_by_range();
    std::filesystem::remove_all(kDir);
    if (failed != 0) return 1;
    std::printf("missing source plan: ok\n");
    return 0;
}
