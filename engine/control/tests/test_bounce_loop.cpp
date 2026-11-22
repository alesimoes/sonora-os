// SPDX-License-Identifier: GPL-3.0-or-later
//
// An offline bounce of a session left in Loop Playback (owner's report,
// 2026-11-22: "it starts and hangs"). The private render took the document's
// loop, its playhead went back to the loop start at the loop end, and the
// render rolled for ever with the progress frozen there. The file is the range
// played once, straight through, whatever the loop; a render that stops
// advancing ends with a reason, counted in blocks and never in time.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "bounce_offline_loop.h"
#include "sonora/bounce.h"
#include "sonora/closed_take.h"
#include "sonora/model/operations.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"
#include "sonora/wav_reader.h"
#include "sonora/wav_writer.h"

#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
            return 1;                                                                     \
        }                                                                                 \
    } while (0)

#define CHECK_SAYS(call, err)                                                             \
    do {                                                                                  \
        if (!(call)) {                                                                    \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (err).c_str());  \
            return 1;                                                                     \
        }                                                                                 \
    } while (0)

namespace {

using namespace sonora;
namespace fs = std::filesystem;

constexpr uint32_t kRate = 48000;
constexpr int64_t kLength = 4 * kRate;   // one region: 4 s

float wave_at(int64_t i) {
    return 0.1f * std::sin(2.0f * 3.14159265f * static_cast<float>(i) / 61.0f);
}

struct Rig {
    std::string dir;
    std::unique_ptr<Session> session;
    std::unique_ptr<model::Document> doc;
};

bool write_source(const std::string& path) {
    WavWriter w;
    if (!w.open(path, kRate, 1, WavWriter::Format::Float32, 0)) return false;
    std::vector<float> data(static_cast<std::size_t>(kLength));
    for (int64_t i = 0; i < kLength; ++i) data[static_cast<std::size_t>(i)] = wave_at(i);
    return w.write(data.data(), data.size()) && w.close();
}

bool place(Rig& r, const std::string& path) {
    const model::TrackEdit& t = *r.doc->current().edit->tracks[0];
    std::string err;
    model::ReplicationUpdate u;
    model::AddSource add;
    add.source.id = r.doc->current().next_id;
    add.source.path = path;
    add.source.channels = 1;
    add.source.length = kLength;
    add.source.format = model::AudioFormat::Float32;
    if (!r.doc->apply(add, u, err)) return false;
    model::PlaceRegion p;
    p.playlist = t.active_playlist;
    p.region.id = r.doc->current().next_id;
    p.region.name = path;
    p.region.position = 0;
    p.region.length = kLength;
    p.region.channels.push_back({add.source.id, 0});
    p.split_right_id = p.region.id + 100;
    return r.doc->apply(p, u, err);
}

bool make_rig(Rig& r, const std::string& dir) {
    fs::remove_all(dir);
    r.dir = dir;
    SessionConfig cfg;
    cfg.dir = dir;
    cfg.name = "Song";
    cfg.track_count = 1;
    cfg.ring_seconds = 0.1;
    cfg.sample_rate = kRate;
    r.session = std::make_unique<Session>(cfg);
    if (!r.session->create_dirs()) return false;
    r.doc = std::make_unique<model::Document>(engine_document(*r.session));
    return write_source(dir + "/Audio Files/a.wav") && place(r, "Audio Files/a.wav");
}

// Loop Playback on over [a, b), as the operator leaves it after looping.
bool set_loop(Rig& r, model::Frames a, model::Frames b) {
    model::SetSettings s;
    s.settings = r.doc->current().settings;
    s.settings.transport.loop = {a, b};
    s.settings.transport.loop_playback = true;
    model::ReplicationUpdate u;
    std::string err;
    return r.doc->apply(s, u, err);
}

bool read_stereo(const std::string& path, std::vector<float>& out, int64_t& frames) {
    WavReader rd;
    std::string e;
    if (!rd.open(path, e) || rd.channels() != 2) return false;
    frames = rd.frames();
    out.assign(static_cast<std::size_t>(frames) * 2, 0.0f);
    return rd.read(0, frames, out.data()) == frames;
}

api::BounceOptions float_options(const char* name) {
    api::BounceOptions o;
    o.format = api::BounceFormat::Float32;
    o.name = name;
    return o;
}

bool bounce(Rig& r, const api::BounceOptions& o, BounceResult& res, std::string& err) {
    return bounce_offline(r.doc->current(), r.dir, o, BounceHooks{}, res, err);
}

int a_looping_session_bounces_straight_through() {
    Rig r;
    CHECK(make_rig(r, "bounce_loop_t1"));
    std::string err;
    BounceResult plain;
    CHECK_SAYS(bounce(r, float_options("Plain"), plain, err), err);
    std::vector<float> whole;
    int64_t whole_frames = 0;
    CHECK(read_stereo(r.dir + "/" + plain.relative_path, whole, whole_frames));
    CHECK(whole_frames == kLength);

    // A loop inside the session, ending well before its end.
    CHECK(set_loop(r, kRate / 2, kRate));
    BounceResult looped;
    CHECK_SAYS(bounce(r, float_options("Looped"), looped, err), err);
    std::vector<float> got;
    int64_t frames = 0;
    CHECK(read_stereo(r.dir + "/" + looped.relative_path, got, frames));
    CHECK(frames == kLength);
    CHECK(got == whole);

    // The Loop range itself, with a warm-up that crosses the loop start.
    api::BounceOptions o = float_options("Loop range");
    o.start = kRate / 2;
    o.end = kRate;
    o.preroll = kRate / 4;
    BounceResult range;
    CHECK_SAYS(bounce(r, o, range, err), err);
    CHECK(read_stereo(r.dir + "/" + range.relative_path, got, frames));
    CHECK(frames == kRate / 2);
    for (int64_t i = 0; i < 2 * frames; ++i) {
        CHECK(got[static_cast<std::size_t>(i)] == whole[static_cast<std::size_t>(kRate + i)]);
    }
    return 0;
}

int the_roll_watch_ends_a_render_that_keeps_nothing() {
    bounce_detail::RollWatch w(3);
    CHECK(w.idle());
    CHECK(w.idle());
    CHECK(w.idle());
    CHECK(!w.idle());
    w.kept();
    for (int i = 0; i < 3; ++i) CHECK(w.idle());
    CHECK(!w.idle());
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += a_looping_session_bounces_straight_through();
    failed += the_roll_watch_ends_a_render_that_keeps_nothing();
    if (failed == 0) std::printf("bounce loop: all passed\n");
    return failed == 0 ? 0 : 1;
}
