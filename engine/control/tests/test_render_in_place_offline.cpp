// SPDX-License-Identifier: GPL-3.0-or-later
//
// Freeze and Commit rendered offline (ADR-0051, amendment 1), against
// in-process render hosts (render_fakes.h). No audio callback runs in this
// file, so nothing here can depend on a deadline: a plug-in slower than its
// block, which failed every live print, prints whole and aligned, whatever
// the track's fader, pan, mute and the session's pan law; a mono track an
// insert widens commits to a new stereo track and refuses a freeze with the
// way out; a hang and a cancel leave no file and no edit.
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "render_fakes.h"
#include "sonora/bounce_offline_inserts.h"
#include "sonora/closed_take.h"
#include "sonora/model/operations.h"
#include "sonora/model/render_in_place.h"
#include "sonora/model/replication.h"
#include "sonora/playback_controller.h"
#include "sonora/render_in_place.h"
#include "sonora/session.h"
#include "sonora/wav_reader.h"
#include "sonora/wav_writer.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

#define CHECK_MSG(cond, msg)                                                         \
    do {                                                                             \
        if (!(cond)) {                                                               \
            std::fprintf(stderr, "FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #cond, \
                         std::string(msg).c_str());                                  \
            return 1;                                                                \
        }                                                                            \
    } while (0)

namespace {

using namespace sonora;
using render_test::FakeBehaviour;
using render_test::FakeFactory;
using render_test::FakeTiming;
namespace fs = std::filesystem;

constexpr uint32_t kRate = 48000;
constexpr uint32_t kBlock = 128;
constexpr int64_t kStart = 5000;
constexpr int64_t kLength = 24000;
constexpr float kGain = 0.25f;
const char* kPlugin = "urn:test:gain";

float sine_at(int64_t i) {
    return 0.1f * std::sin(2.0f * 3.14159265f * static_cast<float>(i % 48) / 48.0f);
}

struct Env {
    FakeBehaviour behaviour;
    plugin::probe::Record record;
    api::PluginInfo info;
    std::shared_ptr<FakeTiming> timing = std::make_shared<FakeTiming>();
    std::shared_ptr<OfflineInsertsEnv> env = std::make_shared<OfflineInsertsEnv>();
};

void make_env(Env& e, bool widening) {
    e.record.outcome = plugin::probe::Outcome::Ok;
    e.record.name = "Gain";
    e.record.audio_in = 1;
    e.record.audio_out = widening ? 2 : 1;
    plugin::probe::Param p;
    p.key = "gain";
    p.default_value = 0.5f;
    e.record.params = {p};
    e.info.name = "Gain";
    e.env->block_frames = kBlock;
    e.env->record = [&e](const std::string& id, uint16_t) -> const plugin::probe::Record* {
        return id == kPlugin ? &e.record : nullptr;
    };
    e.env->info = [&e](const model::PluginRef&) { return &e.info; };
    e.env->timing = e.timing;
    e.env->make_factory = [&e](uint32_t rate, uint32_t block,
                               std::string&) -> std::unique_ptr<RenderHostFactory> {
        return std::make_unique<FakeFactory>(rate, block, e.behaviour, *e.timing, nullptr);
    };
}

struct Rig {
    std::string dir;
    std::unique_ptr<Session> session;
    std::unique_ptr<PlaybackController> ctl;
    std::unique_ptr<model::Document> doc;
    model::Id track = 0;
    model::Id playlist = 0;
};

// One mono track, a sine from kStart, one active insert at kGain, muted,
// panned and pulled down: none of the strip belongs in a print. The clip is cut
// `cut` frames into the file; `declick` is the live session's.
bool make_rig(Rig& r, const std::string& dir, int64_t cut = 0, uint32_t declick = 0) {
    fs::remove_all(dir);
    r.dir = dir;
    SessionConfig cfg;
    cfg.dir = dir;
    cfg.track_count = 1;
    cfg.ring_seconds = 0.1;
    cfg.sample_rate = kRate;
    cfg.playback.declick_frames = declick;
    r.session = std::make_unique<Session>(cfg);
    if (!r.session->create_dirs()) return false;
    r.ctl = std::make_unique<PlaybackController>(*r.session);
    r.doc = std::make_unique<model::Document>(engine_document(*r.session));
    WavWriter w;
    if (!w.open(dir + "/Audio Files/s.wav", kRate, 1, WavWriter::Format::Float32, 0)) return false;
    std::vector<float> data(static_cast<std::size_t>(kLength));
    for (int64_t i = 0; i < kLength; ++i) data[static_cast<std::size_t>(i)] = sine_at(i);
    if (!w.write(data.data(), data.size()) || !w.close()) return false;

    r.track = r.doc->current().edit->tracks[0]->id;
    r.playlist = r.doc->current().edit->tracks[0]->active_playlist;
    std::string err;
    model::ReplicationUpdate u;
    model::AddSource add;
    add.source.id = r.doc->current().next_id;
    add.source.path = "Audio Files/s.wav";
    add.source.channels = 1;
    add.source.length = kLength;
    add.source.format = model::AudioFormat::Float32;
    if (!r.doc->apply(add, u, err)) return false;
    model::PlaceRegion p;
    p.playlist = r.playlist;
    p.region.id = r.doc->current().next_id;
    p.region.name = "r";
    p.region.position = kStart;
    p.region.length = kLength - cut;
    p.region.source_offset = cut;
    p.region.channels.push_back({add.source.id, 0});
    p.split_right_id = p.region.id + 100;
    if (!r.doc->apply(p, u, err)) return false;
    model::AddInsert in;
    in.track = r.track;
    in.insert = r.doc->current().next_id;
    in.slot = 0;
    in.plugin = {model::PluginFormat::Lv2, kPlugin, "Gain", "1"};
    in.params = {model::ParamValue{"gain", kGain}};
    if (!r.doc->apply(in, u, err)) return false;
    model::TrackMix mix = *r.doc->current().mix.find(r.track);
    mix.gain_db = -9.0f;
    mix.pan = 0.7f;
    mix.mute = true;
    return r.doc->apply(model::SetMix{mix}, u, err);
}

bool ask(const Rig& r, model::RenderKind kind, RenderRequest& out, std::string& err) {
    RenderAsk a;
    a.track = r.track;
    a.tail_ms = 0;
    a.sample_rate = kRate;
    return plan_render(r.doc->current(), kind, a, out, err);
}

// To its end; the worker ends by itself, or ctest's timeout says it did not.
void finish(RenderInPlace& rt, RenderResult& res, std::string& err, bool& cancelled) {
    while (!rt.poll(res, err, cancelled)) std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

std::size_t audio_files(const Rig& r) {
    std::size_t n = 0;
    for (const auto& e : fs::directory_iterator(r.dir + "/Audio Files")) {
        (void)e;
        ++n;
    }
    return n;
}

// Side `c` of the print is the source times `gain`, frame for frame.
bool side_is(const Rig& r, const RenderResult& res, uint16_t channels, uint16_t c, float gain) {
    WavReader rd;
    std::string err;
    if (!rd.open(r.dir + "/" + res.relative_path, err) || rd.channels() != channels ||
        rd.frames() != kLength) {
        std::fprintf(stderr, "the print is not %u channels of the length: %s\n", unsigned{channels},
                     err.c_str());
        return false;
    }
    std::vector<float> d(static_cast<std::size_t>(kLength) * channels);
    if (rd.read(0, kLength, d.data()) != kLength) return false;
    for (int64_t i = 0; i < kLength; ++i) {
        const float got = d[static_cast<std::size_t>(i) * channels + c];
        if (std::fabs(got - sine_at(i) * gain) > 1e-6f) {
            std::fprintf(stderr, "side %u frame %lld: %g, wanted %g\n", unsigned{c},
                         static_cast<long long>(i), static_cast<double>(got),
                         static_cast<double>(sine_at(i) * gain));
            return false;
        }
    }
    return true;
}

int a_chain_slower_than_real_time_commits() {
    Rig r;
    CHECK(make_rig(r, "render_offline_t1"));
    Env e;
    e.behaviour.passes_per_block = 3;
    e.behaviour.delay = 300;
    make_env(e, false);
    RenderRequest req;
    std::string err;
    CHECK_MSG(ask(r, model::RenderKind::Commit, req, err), err);
    CHECK(offline_print_possible(r.doc->current(), req, e.env.get()));
    CHECK(!offline_print_possible(r.doc->current(), req, nullptr));
    RenderInPlace rt(*r.session, *r.ctl);
    rt.set_offline(e.env);
    CHECK_MSG(rt.start(r.doc->current(), r.dir, req, nullptr, err), err);
    RenderResult res;
    bool cancelled = false;
    finish(rt, res, err, cancelled);
    CHECK_MSG(err.empty() && !cancelled, err);
    CHECK(res.frames == static_cast<uint64_t>(kLength) && res.start == kStart);
    CHECK(side_is(r, res, 1, 0, kGain));
    CHECK(r.session->transport().state() == TransportState::Stopped);

    std::vector<model::ReplicationUpdate> updates;
    CHECK_MSG(place_render(*r.doc, r.dir, rt.request(), rt.basis(), res, updates, err), err);
    const model::TrackEdit& t = *r.doc->current().edit->tracks[0];
    CHECK(r.doc->current().edit->tracks.size() == 1);
    CHECK(t.active_playlist != r.playlist && !t.inserts[0].active);
    CHECK(model::frozen_playlist(t) == nullptr);
    return 0;
}

int a_widened_track_commits_to_a_stereo_one() {
    Rig r;
    CHECK(make_rig(r, "render_offline_t2"));
    Env e;
    make_env(e, true);
    RenderRequest req;
    std::string err;
    CHECK_MSG(ask(r, model::RenderKind::Freeze, req, err), err);
    RenderInPlace rt(*r.session, *r.ctl);
    rt.set_offline(e.env);
    CHECK(!rt.start(r.doc->current(), r.dir, req, nullptr, err));
    CHECK_MSG(err.find("use Commit") != std::string::npos, err);
    CHECK(audio_files(r) == 1);

    CHECK_MSG(ask(r, model::RenderKind::Commit, req, err), err);
    CHECK_MSG(rt.start(r.doc->current(), r.dir, req, nullptr, err), err);
    RenderResult res;
    bool cancelled = false;
    finish(rt, res, err, cancelled);
    CHECK_MSG(err.empty() && !cancelled, err);
    CHECK(rt.request().to_stereo);
    CHECK(side_is(r, res, 2, 0, kGain) && side_is(r, res, 2, 1, -kGain));

    std::vector<model::ReplicationUpdate> updates;
    // An engine with no strip left for the track refuses it, by its reason,
    // and the file goes.
    const model::MemberCheck full = [](const model::Snapshot&, model::MemberRef m) {
        return std::string(m.get_if<model::AddTrack>() != nullptr ? "no strip is left" : "");
    };
    const model::Snapshot before = r.doc->current();
    const std::string kept = r.dir + "/" + res.relative_path;
    fs::copy_file(kept, r.dir + "/kept.wav");
    CHECK(!place_render(*r.doc, r.dir, rt.request(), rt.basis(), res, updates, err, full));
    CHECK_MSG(err.find("no strip is left") != std::string::npos, err);
    CHECK(!fs::exists(kept) && r.doc->current().edit == before.edit);
    fs::rename(r.dir + "/kept.wav", kept);

    CHECK_MSG(place_render(*r.doc, r.dir, rt.request(), rt.basis(), res, updates, err), err);
    const model::EditState& edit = *r.doc->current().edit;
    CHECK(edit.tracks.size() == 2 && edit.tracks[1]->channels == 2);
    CHECK(edit.tracks[1]->playlists[0]->regions[0].position == kStart);
    CHECK(!edit.tracks[0]->inserts[0].active && edit.tracks[0]->active_playlist != r.playlist);
    return 0;
}

// The print replaces the track, so a hard cut is smoothed in it as it was in
// playback (ADR-0386).
int a_hard_cut_is_smoothed_as_it_played() {
    constexpr int64_t kCut = 1002;   // well off a zero of the sine
    constexpr int64_t kSmooth = 96;
    Rig r;
    CHECK(make_rig(r, "render_offline_t6", kCut, kSmooth));
    Env e;
    make_env(e, false);
    RenderRequest req;
    std::string err;
    CHECK_MSG(ask(r, model::RenderKind::Commit, req, err), err);
    RenderInPlace rt(*r.session, *r.ctl);
    rt.set_offline(e.env);
    CHECK_MSG(rt.start(r.doc->current(), r.dir, req, nullptr, err), err);
    RenderResult res;
    bool cancelled = false;
    finish(rt, res, err, cancelled);
    CHECK_MSG(err.empty() && !cancelled, err);
    WavReader rd;
    CHECK_MSG(rd.open(r.dir + "/" + res.relative_path, err), err);
    std::vector<float> d(static_cast<std::size_t>(kLength - kCut));
    CHECK(rd.read(0, kLength - kCut, d.data()) == kLength - kCut);
    const float hard = std::fabs(sine_at(kCut) * kGain);
    CHECK(hard > 0.01f && std::fabs(d[0]) < hard * 0.05f);
    // The source is a take, so its end is a cut too.
    for (int64_t i = kSmooth; i < kLength - kCut - kSmooth; ++i) {
        const float got = d[static_cast<std::size_t>(i)], want = sine_at(kCut + i) * kGain;
        CHECK_MSG(std::fabs(got - want) <= 1e-6f, "frame " + std::to_string(i) + ": " +
                                                      std::to_string(got) + ", wanted " +
                                                      std::to_string(want));
    }
    return 0;
}

int a_hang_leaves_nothing() {
    Rig r;
    CHECK(make_rig(r, "render_offline_t3"));
    Env e;
    e.behaviour.passes_per_block = 0;
    make_env(e, false);
    RenderRequest req;
    std::string err;
    CHECK_MSG(ask(r, model::RenderKind::Freeze, req, err), err);
    RenderInPlace rt(*r.session, *r.ctl);
    rt.set_offline(e.env);
    CHECK_MSG(rt.start(r.doc->current(), r.dir, req, nullptr, err), err);
    RenderResult res;
    bool cancelled = false;
    finish(rt, res, err, cancelled);
    CHECK(!cancelled && res.relative_path.empty());
    CHECK_MSG(err.find("the render stopped: plug-in 'Gain'") == 0, err);
    CHECK(audio_files(r) == 1);
    return 0;
}

int a_cancel_leaves_nothing() {
    Rig r;
    CHECK(make_rig(r, "render_offline_t4"));
    Env e;
    make_env(e, false);
    RenderRequest req;
    std::string err;
    CHECK_MSG(ask(r, model::RenderKind::Commit, req, err), err);
    RenderInPlace rt(*r.session, *r.ctl);
    rt.set_offline(e.env);
    CHECK_MSG(rt.start(r.doc->current(), r.dir, req, nullptr, err), err);
    rt.cancel();
    RenderResult res;
    bool cancelled = false;
    finish(rt, res, err, cancelled);
    CHECK(cancelled && !err.empty() && res.relative_path.empty());
    CHECK(audio_files(r) == 1);
    return 0;
}

// What still needs the live chain: a real-time-only plug-in, a keyed insert
// and the one insert of ADR-0087.
int what_cannot_render_offline_is_told_apart() {
    Rig r;
    CHECK(make_rig(r, "render_offline_t5"));
    Env e;
    make_env(e, false);
    RenderRequest req;
    std::string err;
    CHECK_MSG(ask(r, model::RenderKind::Commit, req, err), err);
    CHECK(offline_print_possible(r.doc->current(), req, e.env.get()));
    e.info.bridge = api::PluginBridge::Yabridge;
    CHECK(!offline_print_possible(r.doc->current(), req, e.env.get()));
    e.info.bridge = api::PluginBridge::None;
    req.only_insert = r.doc->current().edit->tracks[0]->inserts[0].id;
    CHECK(!offline_print_possible(r.doc->current(), req, e.env.get()));
    req.only_insert = 0;
    model::Snapshot keyed = r.doc->current();
    auto edit = std::make_shared<model::EditState>(*keyed.edit);
    auto track = std::make_shared<model::TrackEdit>(*edit->tracks[0]);
    track->inserts[0].key_bus = 77;
    edit->tracks[0] = track;
    keyed.edit = edit;
    CHECK(!offline_print_possible(keyed, req, e.env.get()));
    return 0;
}

}  // namespace

int main() {
    if (a_chain_slower_than_real_time_commits()) return 1;
    if (a_widened_track_commits_to_a_stereo_one()) return 1;
    if (a_hard_cut_is_smoothed_as_it_played()) return 1;
    if (a_hang_leaves_nothing()) return 1;
    if (a_cancel_leaves_nothing()) return 1;
    if (what_cannot_render_offline_is_told_apart()) return 1;
    std::printf("render_in_place_offline: ok\n");
    return 0;
}
