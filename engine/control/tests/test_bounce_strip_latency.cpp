// SPDX-License-Identifier: GPL-3.0-or-later
//
// An aux return whose insert chain is late (ADR-0027 §10, ADR-0244): its
// Mute lane is read at the frame the chain's output came from, as its
// Volume lane is, so in the compensated bounce both edges land where the
// lanes put them. A plug-in 2000 frames late on the return (2128 with the
// render block): a -12 dB volume dip over [2 s, 4 s) and a mute from 3 s.
// Read at the callback's frame instead, the mute would cut the 2128 frames
// before 3 s that the dip still plays.
#include <cmath>
#include <cstdio>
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
#include "sonora/session.h"
#include "sonora/wav_reader.h"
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

using namespace sonora;
using render_test::FakeBehaviour;
using render_test::FakeFactory;
using render_test::FakeTiming;
namespace fs = std::filesystem;

constexpr uint32_t kRate = 48000;
constexpr uint32_t kBlock = 128;
constexpr uint32_t kDelay = 2000;
constexpr int64_t kLength = 5 * 48000;
constexpr model::Id kBus = 9000;
constexpr int64_t kMuteAt = 144000;
const char* kPlugin = "urn:test:gain";
const std::vector<model::AutomationPoint> kDip = {
    {95904, 0.0f}, {96000, -12.0f}, {192000, -12.0f}, {192096, 0.0f}};
const std::vector<model::AutomationPoint> kMute = {{0, 0.0f}, {kMuteAt, 0.0f}, {kMuteAt, 1.0f}};

float sine_at(int64_t i) {
    return 0.1f * std::sin(2.0f * 3.14159265f * static_cast<float>(i % 48) / 48.0f);
}

bool apply(model::Document& doc, const model::Operation& op) {
    model::ReplicationUpdate u;
    std::string err;
    if (doc.apply(op, u, err)) return true;
    std::fprintf(stderr, "  refused: %s\n", err.c_str());
    return false;
}

model::EditAutomation whole(model::AutomationParam p, std::vector<model::AutomationPoint> pts) {
    model::EditAutomation e;
    e.track = kBus;
    e.param = p;
    e.from = 0;
    e.to = model::kMaxInteger;
    e.points = std::move(pts);
    return e;
}

// One track playing a sine into an aux return with one late insert; with
// `lanes`, the return's dip and mute.
bool make_doc(const std::string& dir, bool lanes, std::unique_ptr<Session>& session,
              model::Snapshot& out) {
    fs::remove_all(dir);
    SessionConfig cfg;
    cfg.dir = dir;
    cfg.track_count = 1;
    cfg.ring_seconds = 0.1;
    cfg.sample_rate = kRate;
    session = std::make_unique<Session>(cfg);
    if (!session->create_dirs()) return false;
    model::Document doc(engine_document(*session));
    WavWriter w;
    if (!w.open(dir + "/Audio Files/s.wav", kRate, 1, WavWriter::Format::Float32, 0)) return false;
    std::vector<float> data(static_cast<std::size_t>(kLength));
    for (int64_t i = 0; i < kLength; ++i) data[static_cast<std::size_t>(i)] = sine_at(i);
    if (!w.write(data.data(), data.size()) || !w.close()) return false;
    const model::TrackEdit& t = *doc.current().edit->tracks[0];
    model::AddSource add;
    add.source.id = doc.current().next_id;
    add.source.path = "Audio Files/s.wav";
    add.source.channels = 1;
    add.source.length = kLength;
    add.source.format = model::AudioFormat::Float32;
    if (!apply(doc, add)) return false;
    model::PlaceRegion p;
    p.playlist = t.active_playlist;
    p.region.id = doc.current().next_id;
    p.region.name = "r";
    p.region.position = 0;
    p.region.length = kLength;
    p.region.channels.push_back({add.source.id, 0});
    p.split_right_id = p.region.id + 100;
    if (!apply(doc, p)) return false;
    if (!apply(doc, model::AddBus{kBus, "Verb", model::BusMix{}})) return false;
    if (!apply(doc, model::SetOutput{t.id, kBus})) return false;
    if (lanes && (!apply(doc, whole(model::AutomationParam::Volume, kDip)) ||
                  !apply(doc, whole(model::AutomationParam::Mute, kMute)))) {
        return false;
    }
    out = doc.current();
    auto edit = std::make_shared<model::EditState>(*out.edit);
    model::PluginRef ref;
    ref.id = kPlugin;
    ref.name = "Gain";
    const model::Id insert = out.next_id + 500;
    for (model::Bus& b : edit->buses) {
        if (b.id == kBus) b.inserts = {model::Insert{insert, 0, ref, true}};
    }
    out.edit = edit;
    out.mix.inserts.push_back(model::InsertMix{insert, false, {model::ParamValue{"gain", 1.0f}}, {}});
    return true;
}

struct Env {
    FakeBehaviour behaviour;
    std::vector<plugin_client::ChainSpec> specs;
    plugin::probe::Record record;
    api::PluginInfo info;
    std::shared_ptr<FakeTiming> timing = std::make_shared<FakeTiming>();
    OfflineInsertsEnv env;
};

void make_env(Env& e) {
    e.behaviour.delay = kDelay;
    e.record.outcome = plugin::probe::Outcome::Ok;
    e.record.name = "Gain";
    plugin::probe::Param p;
    p.key = "gain";
    p.default_value = 1.0f;
    e.record.params = {p};
    e.info.name = "Gain";
    e.info.bridge = api::PluginBridge::None;
    e.env.block_frames = kBlock;
    e.env.record = [&e](const std::string& id, uint16_t) -> const plugin::probe::Record* {
        return id == kPlugin ? &e.record : nullptr;
    };
    e.env.info = [&e](const model::PluginRef&) { return &e.info; };
    e.env.timing = e.timing;
    e.env.make_factory = [&e](uint32_t rate, uint32_t block,
                              std::string&) -> std::unique_ptr<RenderHostFactory> {
        return std::make_unique<FakeFactory>(rate, block, e.behaviour, *e.timing, &e.specs);
    };
}

bool bounce(const std::string& name, bool lanes, std::vector<float>& left) {
    const std::string dir = (fs::temp_directory_path() / ("sonora_strip_latency_" + name)).string();
    std::unique_ptr<Session> session;
    model::Snapshot doc;
    if (!make_doc(dir, lanes, session, doc)) return false;
    Env e;
    make_env(e);
    BounceHooks hooks;
    hooks.inserts = &e.env;
    api::BounceOptions o;
    o.format = api::BounceFormat::Float32;
    o.name = "Strip";
    BounceResult res;
    std::string err;
    if (!bounce_offline(doc, dir, o, hooks, res, err)) {
        std::fprintf(stderr, "  bounce: %s\n", err.c_str());
        return false;
    }
    WavReader rd;
    if (!rd.open(dir + "/" + res.relative_path, err) || rd.channels() != 2) return false;
    std::vector<float> d(static_cast<std::size_t>(rd.frames()) * 2);
    if (rd.read(0, rd.frames(), d.data()) != rd.frames()) return false;
    left.resize(static_cast<std::size_t>(rd.frames()));
    for (std::size_t i = 0; i < left.size(); ++i) left[i] = d[2 * i];
    session.reset();
    std::error_code ec;
    fs::remove_all(dir, ec);
    return true;
}

double rms(const std::vector<float>& v, int64_t from, int64_t to) {
    double sum = 0.0;
    for (int64_t f = from; f < to; ++f) sum += static_cast<double>(v[f]) * v[f];
    return std::sqrt(sum / static_cast<double>(to - from));
}

int test_late_return_mute_and_volume_align() {
    std::vector<float> a;
    std::vector<float> b;
    CHECK(bounce("plain", false, a));
    CHECK(bounce("lanes", true, b));
    CHECK(a.size() == static_cast<std::size_t>(kLength) && b.size() == a.size());
    CHECK(rms(a, 48000, 96000) > 0.01);
    for (int64_t f = 1024; f < 95000; ++f) CHECK(std::fabs(b[f] - a[f]) <= 1e-6f);
    const double dip = 20.0 * std::log10(rms(b, 97024, 142976) / rms(a, 97024, 142976));
    std::printf("  dip: %.4f dB over [97024, 142976)\n", dip);
    CHECK(std::fabs(dip + 12.0) <= 0.05);
    // The 2128 frames before the mute still play the dip: a mute read at
    // the callback's frame cuts them.
    const double tail = 20.0 * std::log10(rms(b, 142400, 143488) / rms(a, 142400, 143488));
    std::printf("  before the mute: %.4f dB over [142400, 143488)\n", tail);
    CHECK(std::fabs(tail + 12.0) <= 0.05);
    for (int64_t f = kMuteAt + 1024; f < 191000; ++f) CHECK(b[f] == 0.0f);
    return 0;
}

}  // namespace

int main() {
    if (test_late_return_mute_and_volume_align() != 0) {
        std::fprintf(stderr, "bounce_strip_latency: failed\n");
        return 1;
    }
    std::printf("bounce_strip_latency: passed\n");
    return 0;
}
