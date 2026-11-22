// SPDX-License-Identifier: GPL-3.0-or-later
// The mix agent's measure render (E2): MixMeasure's figures for a known
// sine, and AgentMeasureJob rendering a one-track session offline on its
// worker: the mix's loudness, peak and crest, the document untouched, no
// file left in the session, an empty session refused at once,
// and a cancel that ends the worker.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "render_fakes.h"
#include "sonora/agent_measure.h"
#include "sonora/bounce_offline_inserts.h"
#include "sonora/closed_take.h"
#include "sonora/model/replication.h"
#include "sonora/session.h"
#include "sonora/wav_writer.h"

namespace {

int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

using namespace sonora;
namespace fs = std::filesystem;

constexpr uint32_t kRate = 48000;
constexpr int64_t kLength = 96000;
constexpr float kAmp = 0.1f;

float sine_at(int64_t i) {
    return kAmp * std::sin(2.0f * 3.14159265f * static_cast<float>(i % 48) / 48.0f);
}

bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

void sine_figures() {
    MixMeasure m;
    CHECK(m.prepare(kRate));
    std::vector<float> l(kLength), r(kLength);
    for (int64_t i = 0; i < kLength; ++i) l[i] = r[i] = sine_at(i);
    m.add(l.data(), r.data(), l.size());
    const api::AgentMeasure got = m.result();
    // A sine's crest is 3.01 dB; 0.1 peak is -20 dBFS; two channels of a
    // 1 kHz sine at -23 dB RMS (K-weighting +0.69 dB there) sum to -20 LUFS.
    CHECK(near(got.crest_db, 3.01, 0.05));
    CHECK(near(got.true_peak_dbtp, -20.0, 0.2));
    CHECK(near(got.integrated_lufs, -20.0, 0.3));
}

// One mono track playing the sine from frame 0 (as test_bounce's rig).
bool make_session(const std::string& dir, model::Snapshot& out) {
    fs::remove_all(dir);
    SessionConfig cfg;
    cfg.dir = dir;
    cfg.track_count = 1;
    cfg.ring_seconds = 0.1;
    cfg.sample_rate = kRate;
    Session session(cfg);
    if (!session.create_dirs()) return false;
    model::Document doc(engine_document(session));
    WavWriter w;
    if (!w.open(dir + "/Audio Files/s.wav", kRate, 1, WavWriter::Format::Float32, 0)) return false;
    std::vector<float> data(kLength);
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
    out = doc.current();
    return true;
}

// Bounded by polls of a worker that ends by itself, not by a clock.
bool await(AgentMeasureJob& job, bool& ok, api::AgentMeasure& m, std::string& why) {
    for (int i = 0; i < 600000; ++i) {
        if (job.finished(ok, m, why)) return true;
        std::this_thread::yield();
    }
    return false;
}

void renders_the_staged_mix() {
    const std::string dir = (fs::temp_directory_path() / "sonora_test_agent_measure").string();
    model::Snapshot staged;
    CHECK(make_session(dir, staged));
    const uint64_t revision = staged.revision;

    AgentMeasureJob job;
    std::string why;
    CHECK(job.start(staged, dir, nullptr, why));
    bool ok = false;
    api::AgentMeasure m;
    CHECK(await(job, ok, m, why));
    if (!ok) std::fprintf(stderr, "measure: %s\n", why.c_str());
    CHECK(ok);
    // Mono at the -3 dB centre on both sides: the sine 3 dB down.
    CHECK(near(m.crest_db, 3.01, 0.1));
    CHECK(near(m.true_peak_dbtp, -23.0, 0.3));
    CHECK(near(m.integrated_lufs, -23.0, 0.5));
    CHECK(staged.revision == revision);
    // Nothing written beside the session's own folders.
    CHECK(!fs::exists(dir + "/Bounced Files") || fs::is_empty(dir + "/Bounced Files"));

    // Started and cancelled: the worker ends, nothing is reported.
    CHECK(job.start(staged, dir, nullptr, why));
    job.cancel();
    CHECK(!job.finished(ok, m, why));

    // Without regions there is nothing to render: refused at once.
    model::Snapshot empty;
    SessionConfig cfg;
    cfg.dir = dir;
    cfg.track_count = 1;
    cfg.sample_rate = kRate;
    empty = engine_document(Session(cfg));
    CHECK(!job.start(empty, dir, nullptr, why) && !why.empty());
    fs::remove_all(dir);
}

std::set<std::string> files_under(const std::string& dir) {
    std::set<std::string> out;
    std::error_code ec;
    for (const auto& f : fs::recursive_directory_iterator(dir, ec)) out.insert(f.path().string());
    return out;
}

// The staged copy with one active gain insert at 0.5, its hosts from
// render_fakes.h as #1169's offline-inserts test builds them.
const char* kGain = "urn:test:gain";

model::Snapshot with_gain_insert(const model::Snapshot& s, float gain) {
    model::Snapshot out = s;
    auto edit = std::make_shared<model::EditState>(*s.edit);
    auto track = std::make_shared<model::TrackEdit>(*edit->tracks[0]);
    model::PluginRef ref;
    ref.id = kGain;
    ref.name = "Gain";
    const model::Id insert = s.next_id + 500;
    track->inserts = {model::Insert{insert, 0, ref, true}};
    edit->tracks[0] = track;
    out.edit = edit;
    out.mix.inserts.push_back(model::InsertMix{insert, false, {model::ParamValue{"gain", gain}}, {}});
    return out;
}

struct GainEnv {
    render_test::FakeBehaviour behaviour;
    std::vector<plugin_client::ChainSpec> specs;
    plugin::probe::Record record;
    api::PluginInfo info;
    std::shared_ptr<render_test::FakeTiming> timing = std::make_shared<render_test::FakeTiming>();
    std::shared_ptr<OfflineInsertsEnv> env = std::make_shared<OfflineInsertsEnv>();
};

void make_gain_env(GainEnv& e) {
    e.record.outcome = plugin::probe::Outcome::Ok;
    e.record.name = "Gain";
    plugin::probe::Param p;
    p.key = "gain";
    p.default_value = 1.0f;
    e.record.params = {p};
    e.info.name = "Gain";
    e.env->block_frames = 128;
    e.env->record = [&e](const std::string& id, uint16_t) -> const plugin::probe::Record* {
        return id == kGain ? &e.record : nullptr;
    };
    e.env->info = [&e](const model::PluginRef&) { return &e.info; };
    e.env->timing = e.timing;
    e.env->make_factory = [&e](uint32_t rate, uint32_t block,
                               std::string&) -> std::unique_ptr<RenderHostFactory> {
        return std::make_unique<render_test::FakeFactory>(rate, block, e.behaviour, *e.timing,
                                                          &e.specs);
    };
}

void renders_through_an_active_insert() {
    const std::string dir =
        (fs::temp_directory_path() / "sonora_test_agent_measure_insert").string();
    model::Snapshot plain;
    CHECK(make_session(dir, plain));
    std::string why;
    bool ok = false;
    api::AgentMeasure bypassed, through;
    AgentMeasureJob job;
    CHECK(job.start(plain, dir, nullptr, why));
    CHECK(await(job, ok, bypassed, why) && ok);

    const model::Snapshot staged = with_gain_insert(plain, 0.5f);
    // No hosting: refused, as an offline bounce is.
    CHECK(!job.start(staged, dir, nullptr, why) && why.find(api::kAgentPolicy) == 0 &&
          why.find("measure.render") != std::string::npos);

    GainEnv e;
    make_gain_env(e);
    const std::set<std::string> before = files_under(dir);
    CHECK(job.start(staged, dir, e.env, why));
    CHECK(await(job, ok, through, why));
    if (!ok) std::fprintf(stderr, "measure: %s\n", why.c_str());
    CHECK(ok && std::isfinite(through.integrated_lufs));
    // Half the amplitude through the plug-in: 6.02 LU down.
    CHECK(near(through.integrated_lufs, bypassed.integrated_lufs - 6.02, 0.3));
    CHECK(e.specs.size() == 1);
    CHECK(files_under(dir) == before);
    fs::remove_all(dir);
}

}  // namespace

int main() {
    sine_figures();
    renders_the_staged_mix();
    renders_through_an_active_insert();
    if (failures == 0) std::printf("agent_measure: ok\n");
    return failures == 0 ? 0 : 1;
}
