// SPDX-License-Identifier: GPL-3.0-or-later
//
// The offline bounce runs plug-in inserts (ADR-0305), against in-process
// render hosts (render_fakes.h): the file is the mix through the plug-in,
// aligned to the frame by the plan's PDC and the pipeline's IPC block; a
// plug-in three times slower than its block still loses nothing; two
// renders are bit-identical; a hang, a crash and a latency change abort
// with the plug-in and its track named and leave no file; a real-time-only
// plug-in turns the bounce real time, with the reason. No wall clock: the
// hosts run only when the bounce sleeps on the fake clock.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "render_fakes.h"
#include "sonora/bounce.h"
#include "sonora/bounce_offline_inserts.h"
#include "sonora/closed_take.h"
#include "sonora/model/operations.h"
#include "sonora/model/replication.h"
#include "sonora/plugin/host_control.h"
#include "sonora/session.h"
#include "sonora/wav_reader.h"
#include "sonora/wav_writer.h"

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            return 1;                                                                  \
        }                                                                              \
    } while (0)

#define CHECK_MSG(cond, msg)                                                           \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #cond,   \
                         std::string(msg).c_str());                                    \
            return 1;                                                                  \
        }                                                                              \
    } while (0)

namespace {

using namespace sonora;
using render_test::FakeBehaviour;
using render_test::FakeFactory;
using render_test::FakeTiming;
namespace fs = std::filesystem;

constexpr uint32_t kRate = 48000;
constexpr uint32_t kBlock = 128;
constexpr int64_t kLength = 24000;
constexpr float kAmp = 0.1f;
const float kCentre = std::pow(10.0f, -3.0f / 20.0f);
const char* kPlugin = "urn:test:gain";

float sine_at(int64_t i) {
    return kAmp * std::sin(2.0f * 3.14159265f * static_cast<float>(i % 48) / 48.0f);
}

struct Rig {
    std::string dir;
    model::Snapshot doc;
    std::unique_ptr<Session> session;
};

// One mono track playing a sine from frame 0, with one active insert of
// kPlugin whose parameter 0 (default 0.5) the document sets to 0.25.
bool make_rig(Rig& r, const std::string& dir) {
    fs::remove_all(dir);
    r.dir = dir;
    SessionConfig cfg;
    cfg.dir = dir;
    cfg.track_count = 1;
    cfg.ring_seconds = 0.1;
    cfg.sample_rate = kRate;
    r.session = std::make_unique<Session>(cfg);
    if (!r.session->create_dirs()) return false;
    model::Document doc(engine_document(*r.session));
    WavWriter w;
    if (!w.open(dir + "/Audio Files/s.wav", kRate, 1, WavWriter::Format::Float32, 0)) return false;
    std::vector<float> data(static_cast<std::size_t>(kLength));
    for (int64_t i = 0; i < kLength; ++i) data[static_cast<std::size_t>(i)] = sine_at(i);
    if (!w.write(data.data(), data.size()) || !w.close()) return false;
    const model::TrackEdit& t = *doc.current().edit->tracks[0];
    std::string err;
    model::ReplicationUpdate u;
    model::AddSource add;
    add.source.id = doc.current().next_id;
    add.source.path = "Audio Files/s.wav";
    add.source.channels = 1;
    add.source.length = kLength;
    add.source.format = model::AudioFormat::Float32;
    if (!doc.apply(add, u, err)) return false;
    model::PlaceRegion p;
    p.playlist = t.active_playlist;
    p.region.id = doc.current().next_id;
    p.region.name = "r";
    p.region.position = 0;
    p.region.length = kLength;
    p.region.channels.push_back({add.source.id, 0});
    p.split_right_id = p.region.id + 100;
    if (!doc.apply(p, u, err)) return false;

    r.doc = doc.current();
    auto edit = std::make_shared<model::EditState>(*r.doc.edit);
    auto track = std::make_shared<model::TrackEdit>(*edit->tracks[0]);
    model::PluginRef ref;
    ref.id = kPlugin;
    ref.name = "Gain";
    const model::Id insert = r.doc.next_id + 500;
    track->inserts = {model::Insert{insert, 0, ref, true}};
    edit->tracks[0] = track;
    r.doc.edit = edit;
    r.doc.mix.inserts.push_back(model::InsertMix{insert, false, {model::ParamValue{"gain", 0.25f}}, {}});
    return true;
}

struct Env {
    FakeBehaviour behaviour;
    api::PluginBridge bridge = api::PluginBridge::None;
    std::vector<plugin_client::ChainSpec> specs;
    plugin::probe::Record record;
    api::PluginInfo info;
    std::shared_ptr<FakeTiming> timing = std::make_shared<FakeTiming>();
    OfflineInsertsEnv env;
};

void make_env(Env& e) {
    e.record.outcome = plugin::probe::Outcome::Ok;
    e.record.name = "Gain";
    plugin::probe::Param p;
    p.key = "gain";
    p.default_value = 0.5f;
    e.record.params = {p};
    e.info.name = "Gain";
    e.info.bridge = e.bridge;
    e.env.block_frames = kBlock;
    e.env.record = [&e](const std::string& id, uint16_t) -> const plugin::probe::Record* {
        return id == kPlugin ? &e.record : nullptr;
    };
    e.env.info = [&e](const model::PluginRef&) { return &e.info; };
    e.env.timing = e.timing;
    e.env.make_factory = [&e](uint32_t rate, uint32_t block, std::string&) -> std::unique_ptr<RenderHostFactory> {
        return std::make_unique<FakeFactory>(rate, block, e.behaviour, *e.timing, &e.specs);
    };
}

bool read_stereo(const std::string& path, std::vector<float>& out, int64_t& frames) {
    WavReader rd;
    std::string e;
    if (!rd.open(path, e) || rd.channels() != 2) return false;
    frames = rd.frames();
    out.assign(static_cast<std::size_t>(frames) * 2, 0.0f);
    return rd.read(0, frames, out.data()) == frames;
}

// The first frame where the file is not the sine through the plug-in's
// gain at the centre pan, on both sides; -1 when every frame is.
int64_t first_wrong(const std::string& path, int64_t frames_wanted, int64_t offset, float gain) {
    std::vector<float> d;
    int64_t frames = 0;
    if (!read_stereo(path, d, frames) || frames != frames_wanted) return 0;
    for (int64_t i = 0; i < frames; ++i) {
        const float want = sine_at(offset + i) * kCentre * gain;
        if (std::fabs(d[std::size_t(2 * i)] - want) > 1e-6f) return i;
        if (std::fabs(d[std::size_t(2 * i + 1)] - want) > 1e-6f) return i;
    }
    return -1;
}

std::size_t bounced_files(const std::string& dir) {
    std::size_t n = 0;
    std::error_code ec;
    for (const auto& f : fs::directory_iterator(dir + "/Bounced Files", ec)) {
        (void)f;
        ++n;
    }
    return n;
}

api::BounceOptions float_options(const char* name) {
    api::BounceOptions o;
    o.format = api::BounceFormat::Float32;
    o.name = name;
    return o;
}

// The plug-in delays by 300 frames and the IPC block adds 128: the plan
// compensates 428, and the render rolls that much earlier, so the file's
// frame 0 is the timeline's frame 0 through the plug-in, at the document's
// value (0.25), not the scan's default (0.5). A range is aligned the same.
int the_file_is_the_mix_through_the_plugin_aligned() {
    Rig r;
    CHECK(make_rig(r, "bounce_inserts_t1"));
    Env e;
    e.behaviour.delay = 300;
    make_env(e);
    BounceHooks hooks;
    hooks.inserts = &e.env;
    api::BounceOptions o = float_options("Mix");
    std::string err;
    CHECK_MSG(bounce_check(r.doc, o, err, &e.env), err);
    BounceResult res;
    CHECK_MSG(bounce_offline(r.doc, r.dir, o, hooks, res, err), err);
    CHECK(res.frames == uint64_t(kLength));
    const int64_t wrong = first_wrong(r.dir + "/" + res.relative_path, kLength, 0, 0.25f);
    CHECK_MSG(wrong == -1, "first wrong frame " + std::to_string(wrong));
    // One host for the one chain, its spec from the scan and the document.
    CHECK(e.specs.size() == 1);
    CHECK(e.specs[0].plugins.size() == 1 && e.specs[0].plugins[0] == kPlugin);
    CHECK(e.specs[0].channels == 1 && e.specs[0].values.size() == 1 && e.specs[0].values[0] == 0.25f);

    o.start = 5000;
    o.end = 9000;
    CHECK_MSG(bounce_offline(r.doc, r.dir, o, hooks, res, err), err);
    CHECK(res.frames == 4000);
    const int64_t wrong2 = first_wrong(r.dir + "/" + res.relative_path, 4000, 5000, 0.25f);
    CHECK_MSG(wrong2 == -1, "first wrong frame " + std::to_string(wrong2));
    return 0;
}

// A plug-in that needs three times its block: the render waits for each
// block, so the file is the same as a fast one's, frame for frame.
int a_slow_plugin_misses_nothing() {
    Rig r;
    CHECK(make_rig(r, "bounce_inserts_t2"));
    Env e;
    e.behaviour.passes_per_block = 3;
    make_env(e);
    BounceHooks hooks;
    hooks.inserts = &e.env;
    BounceResult res;
    std::string err;
    CHECK_MSG(bounce_offline(r.doc, r.dir, float_options("Slow"), hooks, res, err), err);
    const int64_t wrong = first_wrong(r.dir + "/" + res.relative_path, kLength, 0, 0.25f);
    CHECK_MSG(wrong == -1, "first wrong frame " + std::to_string(wrong));
    // It was waited for: at least two sleeps per block beyond the first pass.
    CHECK(e.timing->sleeps >= 3 * uint64_t(kLength / kBlock));
    return 0;
}

// Two renders of one session are the same bytes.
int two_renders_are_identical() {
    Rig r;
    CHECK(make_rig(r, "bounce_inserts_t3"));
    Env e;
    e.behaviour.delay = 77;
    make_env(e);
    BounceHooks hooks;
    hooks.inserts = &e.env;
    BounceResult a, b;
    std::string err;
    CHECK_MSG(bounce_offline(r.doc, r.dir, float_options("A"), hooks, a, err), err);
    CHECK_MSG(bounce_offline(r.doc, r.dir, float_options("B"), hooks, b, err), err);
    // The files' names differ; their samples are the same bits.
    std::vector<float> da, db;
    int64_t na = 0, nb = 0;
    CHECK(read_stereo(r.dir + "/" + a.relative_path, da, na));
    CHECK(read_stereo(r.dir + "/" + b.relative_path, db, nb));
    CHECK(na == kLength && nb == kLength);
    CHECK(std::memcmp(da.data(), db.data(), da.size() * sizeof(float)) == 0);
    return 0;
}

// A hang: no block back for 10 s (on the fake clock) stops the bounce with
// the plug-in and its track named, and leaves no file.
int a_hang_aborts_naming_the_plugin() {
    Rig r;
    CHECK(make_rig(r, "bounce_inserts_t4"));
    Env e;
    e.behaviour.passes_per_block = 0;
    make_env(e);
    BounceHooks hooks;
    hooks.inserts = &e.env;
    BounceResult res;
    std::string err;
    CHECK(!bounce_offline(r.doc, r.dir, float_options("Hang"), hooks, res, err));
    CHECK_MSG(err.find("plug-in 'Gain'") != std::string::npos, err);
    CHECK_MSG(err.find("did not answer for 10 s") != std::string::npos, err);
    CHECK_MSG(err.find("nothing was kept") != std::string::npos, err);
    CHECK(bounced_files(r.dir) == 0);
    return 0;
}

// A host that ends mid-render: the same abort, with how it ended.
int a_crash_aborts_naming_the_plugin() {
    Rig r;
    CHECK(make_rig(r, "bounce_inserts_t5"));
    Env e;
    e.behaviour.crash_after = 40;
    make_env(e);
    BounceHooks hooks;
    hooks.inserts = &e.env;
    BounceResult res;
    std::string err;
    CHECK(!bounce_offline(r.doc, r.dir, float_options("Crash"), hooks, res, err));
    CHECK_MSG(err.find("plug-in 'Gain'") != std::string::npos, err);
    CHECK_MSG(err.find("killed by signal 9") != std::string::npos, err);
    CHECK(bounced_files(r.dir) == 0);
    return 0;
}

// A latency that moves during the render would shift the audio after it:
// the bounce stops instead.
int a_latency_change_aborts() {
    Rig r;
    CHECK(make_rig(r, "bounce_inserts_t6"));
    Env e;
    e.behaviour.relatency_after = 30;
    make_env(e);
    BounceHooks hooks;
    hooks.inserts = &e.env;
    BounceResult res;
    std::string err;
    CHECK(!bounce_offline(r.doc, r.dir, float_options("Moved"), hooks, res, err));
    CHECK_MSG(err.find("changed its latency during the bounce") != std::string::npos, err);
    CHECK(bounced_files(r.dir) == 0);
    return 0;
}

// A plug-in bridged under Wine runs in real time only: offline is refused
// with its reason, and mix.bounce's mode turns real time, saying why.
int a_real_time_only_plugin_falls_back() {
    Rig r;
    CHECK(make_rig(r, "bounce_inserts_t7"));
    Env e;
    e.bridge = api::PluginBridge::Yabridge;
    make_env(e);
    api::BounceOptions o = float_options("Wine");
    std::string err;
    CHECK(!bounce_check(r.doc, o, err, &e.env));
    CHECK_MSG(err == "'Gain' runs in real time only", err);
    std::string reason;
    CHECK(choose_bounce_mode(r.doc, o, &e.env, reason) == api::BounceMode::RealTime);
    CHECK_MSG(reason.find("'Gain' runs in real time only") != std::string::npos, reason);
    // A native one stays offline, and so does a session with no insert.
    Env native;
    make_env(native);
    CHECK(choose_bounce_mode(r.doc, o, &native.env, reason) == api::BounceMode::Offline && reason.empty());
    // No hosting: the mode is the one asked, and the check refuses it.
    CHECK(choose_bounce_mode(r.doc, o, nullptr, reason) == api::BounceMode::Offline && reason.empty());
    CHECK(!bounce_check(r.doc, o, err, nullptr) && err.find("plug-in hosting is not available") != std::string::npos);
    return 0;
}

// A saved look-ahead, phase mode or quality takes effect only at activation,
// and LV2 hands values over in run(): the host must be asked to re-activate,
// or the bounce renders the plug-in's defaults for them (a true-peak limiter
// bounced as a sample-peak one).
int render_hosts_are_asked_to_reactivate() {
    Rig r;
    CHECK(make_rig(r, "bounce_inserts_reactivate"));
    Env e;
    make_env(e);
    BounceHooks hooks;
    hooks.inserts = &e.env;
    BounceResult res;
    std::string err;
    CHECK_MSG(bounce_offline(r.doc, r.dir, float_options("Mix"), hooks, res, err), err);
    CHECK(!e.specs.empty());
    for (const plugin_client::ChainSpec& spec : e.specs)
        CHECK((spec.load_flags & plugin::control::kLoadReactivate) != 0);
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= render_hosts_are_asked_to_reactivate();
    rc |= the_file_is_the_mix_through_the_plugin_aligned();
    rc |= a_slow_plugin_misses_nothing();
    rc |= two_renders_are_identical();
    rc |= a_hang_aborts_naming_the_plugin();
    rc |= a_crash_aborts_naming_the_plugin();
    rc |= a_latency_change_aborts();
    rc |= a_real_time_only_plugin_falls_back();
    if (rc == 0) std::printf("bounce_offline_inserts: ok\n");
    return rc;
}
