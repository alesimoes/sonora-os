// SPDX-License-Identifier: GPL-3.0-or-later
//
// A real-time bounce under delay compensation (plan
// engine.bounce_realtime_lead, ADR-0384). The plan delays every path to the
// slowest chain, so the master at playhead p holds the timeline's p - lead.
// One track plays a single-sample click; another carries an insert the
// resolver reports `lead` frames late (no runner: it plays silence, and
// the click track is delayed by `lead`). Whatever the lead, the click lands
// at file frame c - start, the last frame before `end` is in the file, and
// the file equals the offline bounce of the same range.
//
// The test thread is the audio thread: it calls process() itself, block by
// block, so no wall clock decides what the roll covers. The worker drains
// the tap on its own thread; the loop is bounded in blocks.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/bounce.h"
#include "sonora/closed_take.h"
#include "sonora/master_tap.h"
#include "sonora/model/operations.h"
#include "sonora/model/replication.h"
#include "sonora/playback_controller.h"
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

#define CHECK_SAYS(call, err)                                                                  \
    do {                                                                                       \
        if (!(call)) {                                                                         \
            std::fprintf(stderr, "FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #call,           \
                         (err).c_str());                                                       \
            return 1;                                                                          \
        }                                                                                      \
    } while (0)

namespace {

using namespace sonora;
namespace fs = std::filesystem;

constexpr uint32_t kRate = 48000;
constexpr uint32_t kBlock = 256;
constexpr int64_t kLength = kRate;   // the click source: 1 s
constexpr int64_t kClick = 9000;
constexpr uint64_t kStart = 4800;
constexpr uint64_t kEnd = 14000;
constexpr uint64_t kPreroll = 2400;
constexpr int kMaxBlocks = 20000;
const uint32_t kLeads[] = {0, 37, kBlock - 1, kBlock, 3 * kBlock + 17};

struct Rig {
    std::string dir;
    std::unique_ptr<Session> session;
    model::Snapshot plain;    // the click track alone
    model::Snapshot latent;   // plus the insert the resolver makes late
    std::vector<float> l = std::vector<float>(kBlock);
    std::vector<float> r = std::vector<float>(kBlock);
    uint64_t frame_time = 0;
};

bool apply(model::Document& doc, const model::Operation& op) {
    model::ReplicationUpdate u;
    std::string err;
    if (doc.apply(op, u, err)) return true;
    std::fprintf(stderr, "  refused: %s\n", err.c_str());
    return false;
}

bool make_rig(Rig& r, const std::string& name) {
    r.dir = (fs::temp_directory_path() / ("sonora_rt_lead_" + name)).string();
    fs::remove_all(r.dir);
    SessionConfig cfg;
    cfg.dir = r.dir;
    cfg.track_count = 2;
    cfg.ring_seconds = 0.1;
    cfg.sample_rate = kRate;
    r.session = std::make_unique<Session>(cfg);
    if (!r.session->create_dirs()) return false;
    model::Document doc(engine_document(*r.session));
    WavWriter w;
    if (!w.open(r.dir + "/Audio Files/click.wav", kRate, 1, WavWriter::Format::Float32, 0)) {
        return false;
    }
    std::vector<float> data(static_cast<std::size_t>(kLength), 0.0f);
    data[static_cast<std::size_t>(kClick)] = 1.0f;
    if (!w.write(data.data(), data.size()) || !w.close()) return false;
    const model::TrackEdit& t = *doc.current().edit->tracks[0];
    model::AddSource add;
    add.source.id = doc.current().next_id;
    add.source.path = "Audio Files/click.wav";
    add.source.channels = 1;
    add.source.length = kLength;
    add.source.format = model::AudioFormat::Float32;
    if (!apply(doc, add)) return false;
    model::PlaceRegion p;
    p.playlist = t.active_playlist;
    p.region.id = doc.current().next_id;
    p.region.name = "click";
    p.region.position = 0;
    p.region.length = kLength;
    p.region.channels.push_back({add.source.id, 0});
    p.split_right_id = p.region.id + 100;
    if (!apply(doc, p)) return false;
    r.plain = doc.current();
    model::AddInsert ins;
    ins.track = doc.current().edit->tracks[1]->id;
    ins.insert = doc.current().next_id + 500;
    ins.slot = 0;
    ins.plugin = model::PluginRef{model::PluginFormat::Lv2, "urn:test:late", "Late", "1"};
    if (!apply(doc, ins)) return false;
    r.latent = doc.current();
    return true;
}

void play_block(Rig& r) {
    float* outs[2] = {r.l.data(), r.r.data()};
    backend::AudioBlock b{};
    b.outputs = outs;
    b.output_count = 2;
    b.nframes = kBlock;
    b.frame_time = r.frame_time;
    r.frame_time += kBlock;
    r.session->process(b);
}

// Publishes the plan with `lead` and lets the mix glide in, stopped.
bool use_lead(Rig& r, PlaybackController& ctl, uint32_t lead, std::string& err) {
    if (!ctl.show(r.latent, err)) return false;
    for (int i = 0; i < 16; ++i) {
        play_block(r);
        ctl.pump();
    }
    return ctl.settle(5.0) && ctl.playing_report().compensation_frames == lead;
}

api::BounceOptions range(const std::string& name, uint64_t end) {
    api::BounceOptions o;
    o.mode = api::BounceMode::RealTime;
    o.format = api::BounceFormat::Float32;
    o.start = kStart;
    o.end = end;
    o.preroll = kPreroll;
    o.name = name;
    return o;
}

struct Outcome {
    bool ended = false;
    bool cancelled = false;
    BounceResult res;
    std::string err;
};

// Rolls blocks until the bounce ends. `each` runs after every block.
template <typename Each>
Outcome roll(Rig& r, PlaybackController& ctl, RealTimeBounce& rt, Each each) {
    Outcome o;
    for (int i = 0; i < kMaxBlocks && !o.ended; ++i) {
        play_block(r);
        ctl.pump();
        each();
        o.ended = rt.poll(o.res, o.err, o.cancelled);
        // Stopped: only the worker has something left to do.
        if (!o.ended && r.session->transport().state() == TransportState::Stopped) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    return o;
}

bool read_left(const std::string& path, std::vector<float>& out) {
    WavReader rd;
    std::string e;
    if (!rd.open(path, e) || rd.channels() != 2) return false;
    std::vector<float> d(static_cast<std::size_t>(rd.frames()) * 2);
    if (rd.read(0, rd.frames(), d.data()) != rd.frames()) return false;
    out.resize(static_cast<std::size_t>(rd.frames()));
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = d[2 * i];
    return true;
}

std::size_t bounced_files(const Rig& r) {
    std::size_t n = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(r.dir + "/" + kBouncedDir, ec)) {
        (void)e;
        ++n;
    }
    return n;
}

// The offline bounce of the click track alone: the reference ADR-0305
// already aligns, and the one every lead must reproduce.
bool offline_reference(Rig& r, uint64_t end, std::vector<float>& out) {
    api::BounceOptions o = range("Offline " + std::to_string(end), end);
    o.mode = api::BounceMode::Offline;
    BounceResult res;
    std::string err;
    if (!bounce_offline(r.plain, r.dir, o, BounceHooks{}, res, err)) {
        std::fprintf(stderr, "  offline: %s\n", err.c_str());
        return false;
    }
    return read_left(r.dir + "/" + res.relative_path, out);
}

// The file's only non-zero frame is `at`, equal to the reference's.
int only_click_at(const std::vector<float>& file, const std::vector<float>& ref, int64_t at,
                  uint32_t lead) {
    for (std::size_t i = 0; i < file.size(); ++i) {
        const bool here = static_cast<int64_t>(i) == at;
        if ((file[i] != 0.0f) != here) {
            std::fprintf(stderr, "  lead %u: frame %zu is %g (click wanted at %lld)\n", lead, i,
                         static_cast<double>(file[i]), static_cast<long long>(at));
            return 1;
        }
    }
    // T3: bit-exact. The click path is a delay line and the same gains as
    // offline; no dither or ramp touches a settled float mix.
    CHECK(file.size() == ref.size());
    for (std::size_t i = 0; i < file.size(); ++i) CHECK(file[i] == ref[i]);
    CHECK(ref[static_cast<std::size_t>(at)] != 0.0f);
    return 0;
}

// T1, T2, T3, T5 for every lead.
int click_and_tail_land_where_offline_puts_them() {
    Rig r;
    CHECK(make_rig(r, "align"));
    std::vector<float> ref_mid, ref_tail;
    CHECK(offline_reference(r, kEnd, ref_mid));
    CHECK(offline_reference(r, kClick + 1, ref_tail));
    r.session->reader().start();
    PlaybackController ctl(*r.session);
    uint32_t lead = 0;
    ctl.set_chain_resolver([&lead](const model::TrackEdit&, uint32_t engine_track, ChainBinding& b) {
        b.channel_slot = engine_track;
        b.node_state = engine_track;
        b.latency_frames = lead;
    });
    ctl.apply_mix(r.latent);
    std::string err;
    RealTimeBounce rt(*r.session, ctl);
    for (const uint32_t l : kLeads) {
        lead = l;
        CHECK_SAYS(use_lead(r, ctl, l, err), err);
        for (const uint64_t end : {kEnd, static_cast<uint64_t>(kClick + 1)}) {
            const std::string name = "L" + std::to_string(l) + "_" + std::to_string(end);
            // T5: each bounce after the first is accepted.
            CHECK_SAYS(rt.start(r.latent, r.dir, range(name, end), err), err);
            const Outcome o = roll(r, ctl, rt, [] {});
            CHECK(o.ended);
            if (!o.err.empty()) std::fprintf(stderr, "  lead %u end %llu: %s\n", l,
                                             static_cast<unsigned long long>(end), o.err.c_str());
            CHECK(o.err.empty() && !o.cancelled);
            CHECK(r.session->transport().state() == TransportState::Stopped);
            CHECK(o.res.dropout_count == 0);
            CHECK(o.res.frames == end - kStart);
            std::vector<float> file;
            CHECK(read_left(r.dir + "/" + o.res.relative_path, file));
            // T2: exactly end - start frames, the last one present.
            CHECK(file.size() == end - kStart);
            const auto& ref = end == kEnd ? ref_mid : ref_tail;
            CHECK(only_click_at(file, ref, kClick - static_cast<int64_t>(kStart), l) == 0);
        }
    }
    return 0;
}

// T4: a plan published mid-bounce with another compensation would shift
// every frame after it; the bounce says so and keeps nothing.
int a_lead_change_mid_bounce_fails_and_keeps_nothing() {
    Rig r;
    CHECK(make_rig(r, "change"));
    r.session->reader().start();
    PlaybackController ctl(*r.session);
    uint32_t lead = 0;
    ctl.set_chain_resolver([&lead](const model::TrackEdit&, uint32_t engine_track, ChainBinding& b) {
        b.channel_slot = engine_track;
        b.node_state = engine_track;
        b.latency_frames = lead;
    });
    ctl.apply_mix(r.latent);
    std::string err;
    CHECK_SAYS(use_lead(r, ctl, 0, err), err);
    RealTimeBounce rt(*r.session, ctl);
    const std::size_t before = bounced_files(r);
    CHECK_SAYS(rt.start(r.latent, r.dir, range("Change", 30000), err), err);
    bool changed = false;
    const Outcome o = roll(r, ctl, rt, [&] {
        if (!changed && r.session->transport().playhead() >= kStart + 2000) {
            changed = true;
            lead = kBlock;
            std::string e;
            ctl.show(r.latent, e);
        }
    });
    CHECK(changed && o.ended && !o.cancelled);
    std::fprintf(stderr, "  change: '%s'\n", o.err.c_str());
    CHECK(o.err.find("delay compensation changed") != std::string::npos);
    CHECK(bounced_files(r) == before);
    CHECK(r.session->transport().state() == TransportState::Stopped);
    return 0;
}

// A disk miss is marked at the playhead that read the chunk; its silence
// reaches the file `lead` frames later, at playhead - start.
int a_disk_mark_lands_where_its_silence_does() {
    MasterTap tap(4096);
    tap.start_at(kStart + 300, 300);
    tap.mark(kStart - 1, kDropoutDisk);   // warm-up: not in the file
    tap.mark(kStart + 10, kDropoutDisk);
    DropoutRing::Mark m;
    CHECK(tap.marks().pop(m));
    CHECK(m.frame == 10);
    CHECK(!tap.marks().pop(m));
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    failures += click_and_tail_land_where_offline_puts_them();
    failures += a_lead_change_mid_bounce_fails_and_keeps_nothing();
    failures += a_disk_mark_lands_where_its_silence_does();
    if (failures != 0) {
        std::fprintf(stderr, "bounce_realtime_lead: %d failed\n", failures);
        return 1;
    }
    std::printf("bounce_realtime_lead: passed\n");
    return 0;
}
