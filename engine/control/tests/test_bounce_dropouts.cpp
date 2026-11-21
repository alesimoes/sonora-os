// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0306: a real-time bounce that meets a dropout says so. Before it, a
// backend xrun or a plug-in host's refused block during the roll left a file
// reported as OK; now each is counted, placed at the file frame the roll had
// reached, and the file is kept but flagged, or with stop_on_dropout
// abandoned at the first one. The audio thread is driven block by block from
// here, held at a frame and released, so a position is checked to within one
// block with no sleep standing in for an event.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include "sonora/bounce.h"
#include "sonora/bounce_dropouts.h"
#include "sonora/closed_take.h"
#include "sonora/dropout_ring.h"
#include "sonora/master_tap.h"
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

// Counts the allocations made while armed: the audio thread's marks make none.
std::atomic<bool> g_count_allocs{false};
std::atomic<int> g_allocs{0};

void* operator new(std::size_t n) {
    if (g_count_allocs.load(std::memory_order_relaxed)) g_allocs.fetch_add(1);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace sonora;
namespace fs = std::filesystem;

constexpr uint32_t kRate = 48000;
constexpr uint32_t kBlock = 256;
constexpr int64_t kLength = 48000;

// Bounded by wall time, generously: the waits end on an event, this only
// stops a hung test.
std::chrono::steady_clock::time_point deadline() {
    return std::chrono::steady_clock::now() + std::chrono::seconds(120);
}

struct Rig {
    std::string dir;
    std::unique_ptr<Session> session;
    std::unique_ptr<model::Document> doc;
};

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
    r.doc = std::make_unique<model::Document>(engine_document(*r.session));
    WavWriter w;
    if (!w.open(dir + "/Audio Files/s.wav", kRate, 1, WavWriter::Format::Float32, 0)) return false;
    std::vector<float> data(static_cast<std::size_t>(kLength), 0.1f);
    if (!w.write(data.data(), data.size()) || !w.close()) return false;
    const model::TrackEdit& t = *r.doc->current().edit->tracks[0];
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
    p.playlist = t.active_playlist;
    p.region.id = r.doc->current().next_id;
    p.region.name = "r";
    p.region.position = 0;
    p.region.length = kLength;
    p.region.channels.push_back({add.source.id, 0});
    p.split_right_id = p.region.id + 100;
    return r.doc->apply(p, u, err);
}

std::size_t bounced_files(const std::string& dir) {
    std::size_t n = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir + "/Bounced Files", ec)) {
        (void)e;
        ++n;
    }
    return n;
}

// The audio thread, held while rolling once the playhead reaches `limit`.
struct GatedDriver {
    explicit GatedDriver(Session& s) : s_(s) {
        thread_ = std::thread([this] {
            std::vector<float> l(kBlock), rr(kBlock);
            float* outs[2] = {l.data(), rr.data()};
            uint64_t n = 0;
            while (run_.load()) {
                const bool rolling = s_.transport().state() != TransportState::Stopped;
                if (rolling && s_.transport().playhead() >= limit_.load()) {
                    std::this_thread::yield();
                    continue;
                }
                backend::AudioBlock b{};
                b.outputs = outs;
                b.output_count = 2;
                b.nframes = kBlock;
                b.frame_time = n++ * kBlock;
                s_.process(b);
                if (!rolling) std::this_thread::sleep_for(std::chrono::microseconds(500));
            }
        });
    }
    ~GatedDriver() {
        run_.store(false);
        thread_.join();
    }
    // Lets the roll run up to `frame` and returns once it is there (or
    // stopped short of it).
    bool run_to(uint64_t frame, PlaybackController& ctl) {
        limit_.store(frame);
        for (const auto until = deadline(); std::chrono::steady_clock::now() < until;) {
            ctl.pump();
            if (s_.transport().state() != TransportState::Stopped &&
                s_.transport().playhead() >= frame) {
                return true;
            }
            std::this_thread::yield();
        }
        return false;
    }
    void release() { limit_.store(UINT64_MAX); }
    Session& s_;
    std::atomic<bool> run_{true};
    std::atomic<uint64_t> limit_{0};
    std::thread thread_;
};

struct Counters {
    std::atomic<uint64_t> xruns{0};
    std::atomic<uint64_t> plugin{0};
    BounceDropoutSources sources() {
        BounceDropoutSources s;
        s.xruns = [this]() { return xruns.load(); };
        s.plugin_late = [this]() { return plugin.load(); };
        return s;
    }
};

bool near(uint64_t at, uint64_t want) {
    return at + kBlock >= want && at <= want + kBlock;
}

struct Outcome {
    BounceResult res;
    std::string err;
    bool cancelled = false;
    bool ended = false;
};

void finish(RealTimeBounce& rt, PlaybackController& ctl, Outcome& o) {
    for (const auto until = deadline(); !o.ended && std::chrono::steady_clock::now() < until;) {
        ctl.pump();
        o.ended = rt.poll(o.res, o.err, o.cancelled);
        if (!o.ended) std::this_thread::yield();
    }
}

// 300 marks for a 256-entry ring: the count stays exact and the first
// positions are kept, in order.
int the_count_is_exact_past_the_ring() {
    DropoutRing ring;
    for (uint64_t i = 0; i < 300; ++i) ring.push(i * 10, kDropoutDisk);
    CHECK(ring.lost() == 44);
    BounceDropoutCollector c;
    c.begin();
    c.sample(ring, 3000);
    CHECK(c.count() == 300);
    CHECK(c.dropouts().size() == api::kBounceMaxDropouts);
    for (std::size_t i = 0; i < c.dropouts().size(); ++i) {
        CHECK(c.dropouts()[i].frame == i * 10);
        CHECK(c.dropouts()[i].kind == api::BounceDropoutKind::Disk);
    }
    return 0;
}

// The audio thread's side on a full ring: a mark and a push past the tap's
// room allocate nothing and only count.
int a_full_ring_allocates_nothing() {
    MasterTap tap(64);
    tap.start_at(0);
    float l[kBlock] = {};
    float r[kBlock] = {};
    g_allocs = 0;
    g_count_allocs = true;
    for (uint32_t i = 0; i < 400; ++i) {
        tap.mark(uint64_t{i} * kBlock, kDropoutDisk);
        tap.push(l, r, kBlock, uint64_t{i} * kBlock);
    }
    g_count_allocs = false;
    CHECK(g_allocs.load() == 0);
    CHECK(tap.marks().lost() != 0);
    CHECK(tap.lost_frames() != 0);
    return 0;
}

// Counters only another thread sees go where the roll had got to, and two
// dropouts keep their order whichever source gave them first.
int sources_are_placed_and_ordered() {
    Counters k;
    BounceDropoutCollector c(k.sources());
    k.xruns = 7;   // before the bounce: not its own
    c.begin();
    DropoutRing ring;
    k.plugin = 1;
    c.sample(ring, 1000);
    ring.push(500, kDropoutTap);
    k.xruns = 9;
    c.sample(ring, 2000);
    CHECK(c.count() == 4);
    const auto& d = c.dropouts();
    CHECK(d.size() == 4);
    CHECK(d[0].frame == 500 && d[0].kind == api::BounceDropoutKind::Tap);
    CHECK(d[1].frame == 1000 && d[1].kind == api::BounceDropoutKind::Plugin);
    CHECK(d[2].frame == 2000 && d[2].kind == api::BounceDropoutKind::AudioDevice);
    CHECK(d[3].frame == 2000 && d[3].kind == api::BounceDropoutKind::AudioDevice);
    return 0;
}

struct Live {
    Rig r;
    std::unique_ptr<PlaybackController> ctl;
};

bool make_live(Live& l, const std::string& dir) {
    if (!make_rig(l.r, dir)) return false;
    l.r.session->reader().start();
    l.ctl = std::make_unique<PlaybackController>(*l.r.session);
    std::string err;
    if (!l.ctl->show(l.r.doc->current(), err) || !l.ctl->settle(5.0)) return false;
    l.ctl->apply_mix(l.r.doc->current());
    return true;
}

api::BounceOptions options() {
    api::BounceOptions o;
    o.mode = api::BounceMode::RealTime;
    o.format = api::BounceFormat::Float32;
    o.start = 0;
    o.end = kLength;
    o.name = "Live";
    return o;
}

// The regression: an xrun and a plug-in's late block mid-roll. Before
// ADR-0306 this bounce ended OK with no word of either.
int an_xrun_and_a_late_plugin_block_are_reported() {
    Live l;
    CHECK(make_live(l, "bounce_dropouts_t1"));
    Counters k;
    RealTimeBounce rt(*l.r.session, *l.ctl, k.sources());
    Outcome out;
    {
        GatedDriver audio(*l.r.session);
        std::string err;
        CHECK(rt.start(l.r.doc->current(), l.r.dir, options(), err));
        CHECK(audio.run_to(12000, *l.ctl));
        k.xruns.fetch_add(1);
        BounceResult none;
        bool c = false;
        CHECK(!rt.poll(none, err, c));
        CHECK(audio.run_to(30000, *l.ctl));
        k.plugin.fetch_add(1);
        CHECK(!rt.poll(none, err, c));
        audio.release();
        finish(rt, *l.ctl, out);
    }
    CHECK(out.ended && !out.cancelled);
    CHECK(out.err.empty());
    CHECK(out.res.frames == static_cast<uint64_t>(kLength));
    CHECK(out.res.dropout_count == 2);
    CHECK(out.res.dropouts.size() == 2);
    CHECK(out.res.dropouts[0].kind == api::BounceDropoutKind::AudioDevice);
    CHECK(near(out.res.dropouts[0].frame, 12000));
    CHECK(out.res.dropouts[1].kind == api::BounceDropoutKind::Plugin);
    CHECK(near(out.res.dropouts[1].frame, 30000));
    // Kept, with its full path, and never Done.
    CHECK(out.res.absolute_path ==
          fs::absolute(l.r.dir + "/" + out.res.relative_path).lexically_normal().string());
    CHECK(fs::exists(out.res.absolute_path));
    std::string text;
    CHECK(api::bounce_finish(out.res.relative_path, out.res.absolute_path,
                             out.res.dropout_count, out.res.dropouts, false, text) ==
          api::BounceState::FinishedWithDropouts);
    CHECK(text.find("\ndropouts=2 ") != std::string::npos);
    return 0;
}

// stop_on_dropout: the first dropout stops the roll and nothing is kept;
// the report names that one.
int stop_on_dropout_abandons_the_file() {
    Live l;
    CHECK(make_live(l, "bounce_dropouts_t2"));
    Counters k;
    RealTimeBounce rt(*l.r.session, *l.ctl, k.sources());
    api::BounceOptions o = options();
    o.stop_on_dropout = true;
    Outcome out;
    {
        GatedDriver audio(*l.r.session);
        std::string err;
        CHECK(rt.start(l.r.doc->current(), l.r.dir, o, err));
        CHECK(audio.run_to(9000, *l.ctl));
        k.xruns.fetch_add(1);
        BounceResult none;
        bool c = false;
        CHECK(!rt.poll(none, err, c));
        audio.release();
        finish(rt, *l.ctl, out);
    }
    CHECK(out.ended && !out.cancelled);
    api::BounceReport rep;
    std::string why;
    CHECK(api::parse_bounce_report(out.err, rep, why));
    CHECK(rep.dropout_count >= 1 && rep.dropouts.size() == 1);
    CHECK(rep.dropouts[0].kind == api::BounceDropoutKind::AudioDevice);
    CHECK(near(rep.dropouts[0].frame, 9000));
    CHECK(rep.absolute_path.empty());
    CHECK(bounced_files(l.r.dir) == 0);
    return 0;
}

// No dropout: as before, with the path filled in.
int a_clean_roll_is_ok() {
    Live l;
    CHECK(make_live(l, "bounce_dropouts_t3"));
    Counters k;
    RealTimeBounce rt(*l.r.session, *l.ctl, k.sources());
    Outcome out;
    {
        GatedDriver audio(*l.r.session);
        std::string err;
        CHECK(rt.start(l.r.doc->current(), l.r.dir, options(), err));
        audio.release();
        finish(rt, *l.ctl, out);
    }
    CHECK(out.ended && !out.cancelled && out.err.empty());
    CHECK(out.res.dropout_count == 0 && out.res.dropouts.empty());
    CHECK(fs::exists(out.res.absolute_path));
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= the_count_is_exact_past_the_ring();
    rc |= a_full_ring_allocates_nothing();
    rc |= sources_are_placed_and_ordered();
    rc |= an_xrun_and_a_late_plugin_block_are_reported();
    rc |= stop_on_dropout_abandons_the_file();
    rc |= a_clean_roll_is_ok();
    if (rc == 0) std::printf("bounce_dropouts: ok\n");
    return rc;
}
