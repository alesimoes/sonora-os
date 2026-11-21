// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bounce of a range (ADR-0302): the offline file of [a, b) is frames [a, b)
// of the whole-session file, whatever the warm-up; the warm-up clamps at
// frame 0 and is never written; a tail past the last region is silence of
// the asked length; the real-time tap keeps frames from `start` only; the
// file name carries a file-safe stamp, the stems' too; a missing source
// refuses only when the render reaches it.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "bounce_range.h"
#include "sonora/bounce.h"
#include "sonora/closed_take.h"
#include "sonora/missing_source.h"
#include "sonora/model/operations.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"
#include "sonora/stems.h"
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
constexpr int64_t kLength = 96000;   // each region: 2 s
constexpr int64_t kGap = 48000;      // silence between the two regions

float wave_at(int64_t i, int which) {
    const float period = which == 0 ? 48.0f : 37.0f;
    return 0.1f * std::sin(2.0f * 3.14159265f * static_cast<float>(i) / period);
}

struct Rig {
    std::string dir;
    std::unique_ptr<Session> session;
    std::unique_ptr<model::Document> doc;
};

bool write_source(const std::string& path, int which) {
    WavWriter w;
    if (!w.open(path, kRate, 1, WavWriter::Format::Float32, 0)) return false;
    std::vector<float> data(static_cast<std::size_t>(kLength));
    for (int64_t i = 0; i < kLength; ++i) data[static_cast<std::size_t>(i)] = wave_at(i, which);
    return w.write(data.data(), data.size()) && w.close();
}

bool place(Rig& r, const std::string& path, model::Frames at) {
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
    p.region.position = at;
    p.region.length = kLength;
    p.region.channels.push_back({add.source.id, 0});
    p.split_right_id = p.region.id + 100;
    return r.doc->apply(p, u, err);
}

// One mono track: a.wav at 0, a gap, b.wav after it. The session is named,
// so the stamp follows a known name.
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
    return write_source(dir + "/Audio Files/a.wav", 0) &&
           write_source(dir + "/Audio Files/b.wav", 1) && place(r, "Audio Files/a.wav", 0) &&
           place(r, "Audio Files/b.wav", kLength + kGap);
}

bool read_stereo(const std::string& path, std::vector<float>& out, int64_t& frames) {
    WavReader rd;
    std::string e;
    if (!rd.open(path, e) || rd.channels() != 2) return false;
    frames = rd.frames();
    out.assign(static_cast<std::size_t>(frames) * 2, 0.0f);
    return rd.read(0, frames, out.data()) == frames;
}

api::BounceOptions float_options() {
    api::BounceOptions o;
    o.format = api::BounceFormat::Float32;
    return o;
}

bool bounce(Rig& r, const api::BounceOptions& o, BounceResult& res, std::string& err) {
    return bounce_offline(r.doc->current(), r.dir, o, BounceHooks{}, res, err);
}

// Frames [a, a + n) of `whole` equal `part` sample for sample.
bool is_cut_of(const std::vector<float>& whole, const std::vector<float>& part, int64_t a,
               int64_t n) {
    for (int64_t i = 0; i < 2 * n; ++i) {
        if (whole[static_cast<std::size_t>(2 * a + i)] != part[static_cast<std::size_t>(i)]) {
            return false;
        }
    }
    return true;
}

int a_range_is_a_cut_of_the_whole_bounce_whatever_the_warm_up() {
    Rig r;
    CHECK(make_rig(r, "bounce_range_t1"));
    std::string err;
    BounceResult whole_res;
    api::BounceOptions o = float_options();
    o.name = "Whole";
    CHECK_SAYS(bounce(r, o, whole_res, err), err);
    std::vector<float> whole;
    int64_t whole_frames = 0;
    CHECK(read_stereo(r.dir + "/" + whole_res.relative_path, whole, whole_frames));
    CHECK(whole_frames == 2 * kLength + kGap);

    // Across both regions and the gap, starting off a block boundary.
    const int64_t a = 70001;
    const int64_t b = kLength + kGap + 20003;
    for (const uint64_t preroll : {uint64_t{0}, uint64_t{2 * kRate}, uint64_t{777}}) {
        o.name = "Range " + std::to_string(preroll);
        o.start = static_cast<uint64_t>(a);
        o.end = static_cast<uint64_t>(b);
        o.preroll = preroll;
        BounceResult res;
        CHECK_SAYS(bounce(r, o, res, err), err);
        CHECK(res.frames == static_cast<uint64_t>(b - a));
        std::vector<float> part;
        int64_t frames = 0;
        CHECK(read_stereo(r.dir + "/" + res.relative_path, part, frames));
        CHECK(frames == b - a);
        CHECK(is_cut_of(whole, part, a, b - a));
        WavReader rd;
        CHECK(rd.open(r.dir + "/" + res.relative_path, err));
        CHECK(rd.time_reference() == static_cast<uint64_t>(a));
    }

    // A warm-up longer than the time before the start clamps at frame 0.
    o.name = "Clamped";
    o.start = 1000;
    o.end = 5000;
    o.preroll = 10 * kRate;
    CHECK(bounce_detail::roll_from(o) == 0);
    BounceResult res;
    CHECK_SAYS(bounce(r, o, res, err), err);
    std::vector<float> part;
    int64_t frames = 0;
    CHECK(read_stereo(r.dir + "/" + res.relative_path, part, frames));
    CHECK(frames == 4000);
    CHECK(is_cut_of(whole, part, 1000, 4000));
    return 0;
}

int a_tail_past_the_last_region_is_written_as_asked() {
    Rig r;
    CHECK(make_rig(r, "bounce_range_t2"));
    const int64_t extent = 2 * kLength + kGap;
    const int64_t tail = 3 * kRate;
    api::BounceOptions o = float_options();
    o.name = "Tail";
    o.start = static_cast<uint64_t>(extent - 1000);
    o.end = static_cast<uint64_t>(extent + tail);
    BounceResult res;
    std::string err;
    CHECK_SAYS(bounce(r, o, res, err), err);
    CHECK(res.frames == static_cast<uint64_t>(1000 + tail));
    std::vector<float> d;
    int64_t frames = 0;
    CHECK(read_stereo(r.dir + "/" + res.relative_path, d, frames));
    float before = 0.0f, after = 0.0f;
    for (int64_t i = 0; i < 1000; ++i) before = std::max(before, std::fabs(d[static_cast<std::size_t>(2 * i)]));
    for (int64_t i = 1000; i < frames; ++i) after = std::max(after, std::fabs(d[static_cast<std::size_t>(2 * i)]));
    CHECK(before > 0.01f);   // the end of b.wav
    CHECK(after == 0.0f);    // no insert rings here: the tail is silence
    return 0;
}

int empty_ranges_are_refused_and_leave_no_file() {
    Rig r;
    CHECK(make_rig(r, "bounce_range_t3"));
    std::string err;
    BounceResult res;
    api::BounceOptions o = float_options();
    o.start = 5000;
    o.end = 5000;
    o.preroll = kRate;
    CHECK(!bounce_check(r.doc->current(), o, err));
    CHECK(err.find("nothing to bounce") != std::string::npos);
    CHECK(!bounce(r, o, res, err));
    o.end = 4000;   // end before start
    CHECK(!bounce(r, o, res, err));
    CHECK(err.find("nothing to bounce") != std::string::npos);
    o.start = static_cast<uint64_t>(2 * kLength + kGap);   // from the extent, end 0
    o.end = 0;
    CHECK(!bounce(r, o, res, err));
    std::size_t files = 0;
    for (const auto& e : fs::directory_iterator(r.dir + "/Bounced Files")) {
        (void)e;
        ++files;
    }
    CHECK(files == 0);
    return 0;
}

int the_name_carries_a_file_safe_stamp() {
    CHECK(bounce_detail::range_stamp(0, 0, 999, kRate).empty());
    CHECK(bounce_detail::range_stamp(12 * kRate + 14400, 24 * kRate + 38400, 24 * kRate + 38400,
                                     kRate) == " 00m12s300-00m24s800");
    CHECK(bounce_detail::range_stamp(0, 61 * kRate, 61 * kRate, kRate) ==
          " 00m00s000-01m01s000");
    // End 0 is the session's end, named by its frame.
    CHECK(bounce_detail::range_stamp(kRate, 0, 3 * kRate, kRate) == " 00m01s000-00m03s000");

    Rig r;
    CHECK(make_rig(r, "bounce_range_t4"));
    std::string err;
    BounceResult res;
    api::BounceOptions o = float_options();
    o.start = 12 * kRate / 10;   // 1.2 s
    o.end = 3 * kRate;
    CHECK_SAYS(bounce(r, o, res, err), err);
    CHECK(res.relative_path == "Bounced Files/Song Bounce 00m01s200-00m03s000_01.wav");
    CHECK(res.relative_path.find(':') == std::string::npos);
    o.start = 0;
    o.end = 0;
    CHECK_SAYS(bounce(r, o, res, err), err);
    CHECK(res.relative_path == "Bounced Files/Song Bounce_01.wav");
    o.start = kRate;
    o.name = "Mine";   // a name the operator typed is kept as typed
    CHECK_SAYS(bounce(r, o, res, err), err);
    CHECK(res.relative_path == "Bounced Files/Mine_01.wav");
    return 0;
}

int stems_of_a_range_have_its_length_and_stamp() {
    Rig r;
    CHECK(make_rig(r, "bounce_range_t5"));
    api::StemsOptions so;
    so.base = float_options();
    so.base.name = "Cut";
    so.base.start = kRate;
    so.base.end = 3 * kRate;
    so.base.preroll = kRate / 2;
    StemsResult out;
    std::string err;
    CHECK_SAYS(stems_offline(r.doc->current(), r.dir, so, BounceHooks{}, out, err), err);
    CHECK(out.frames == 2 * kRate);
    CHECK(!out.files.empty());
    for (const std::string& f : out.files) {
        CHECK(f.find(" 00m01s000-00m03s000.wav") != std::string::npos);
        WavReader rd;
        CHECK(rd.open(r.dir + "/" + f, err));
        CHECK(rd.frames() == static_cast<int64_t>(2 * kRate));
    }
    return 0;
}

int a_missing_source_refuses_only_where_the_render_reaches() {
    Rig r;
    CHECK(make_rig(r, "bounce_range_t6"));
    CHECK(fs::remove(r.dir + "/Audio Files/b.wav"));
    const model::Snapshot s = r.doc->current();
    api::BounceOptions o = float_options();
    const auto refusal = [&]() {
        return missing_source::render_refusal(s, r.dir, bounce_detail::roll_from(o), o.end,
                                              "bounce");
    };
    o.start = 1000;
    o.end = kLength;   // a.wav only
    CHECK(refusal().empty());
    o.end = kLength + kGap + 10;   // reaches b.wav
    const std::string why = refusal();
    CHECK(why.find("b.wav") != std::string::npos);
    CHECK(why.find("a.wav") == std::string::npos);
    // The warm-up is played, so a missing file under it refuses too.
    o.start = static_cast<uint64_t>(2 * kLength + kGap + 1000);
    o.end = o.start + 1000;
    CHECK(refusal().empty());
    o.start = static_cast<uint64_t>(2 * kLength + kGap) - 10;
    CHECK(!refusal().empty());
    o.start = static_cast<uint64_t>(2 * kLength + kGap + 1000);
    o.preroll = 2000;
    CHECK(!refusal().empty());
    return 0;
}

// The tap's gate: frames before start_at() never reach the ring, a block
// that crosses it is cut to the frame.
int the_tap_keeps_frames_from_the_start_only() {
    MasterTap tap(4096);
    tap.start_at(1000);
    std::vector<float> l(256), r(256);
    for (int i = 0; i < 256; ++i) {
        l[static_cast<std::size_t>(i)] = static_cast<float>(i);
        r[static_cast<std::size_t>(i)] = -static_cast<float>(i);
    }
    tap.push(l.data(), r.data(), 256, 512);    // all before
    tap.push(l.data(), r.data(), 256, 744);    // ends exactly at 1000
    CHECK(tap.frames_available() == 0);
    tap.push(l.data(), r.data(), 256, 900);    // crosses: from frame 1000
    CHECK(tap.frames_available() == 156);
    float out[2];
    CHECK(tap.read(out, 1) == 1);
    CHECK(out[0] == 100.0f && out[1] == -100.0f);
    tap.push(l.data(), r.data(), 256, 1156);   // after: whole
    CHECK(tap.frames_available() == 155 + 256);
    CHECK(tap.lost_frames() == 0);
    return 0;
}

// The audio thread for the real-time roll, as test_bounce's.
struct Driver {
    explicit Driver(Session& s) : s_(s) {
        thread_ = std::thread([this] {
            std::vector<float> l(256), rr(256);
            float* outs[2] = {l.data(), rr.data()};
            uint64_t n = 0;
            while (run_.load()) {
                backend::AudioBlock b{};
                b.outputs = outs;
                b.output_count = 2;
                b.nframes = 256;
                b.frame_time = n++ * 256;
                s_.process(b);
                std::this_thread::sleep_for(std::chrono::microseconds(1500));
            }
        });
    }
    ~Driver() {
        run_.store(false);
        thread_.join();
    }
    Session& s_;
    std::atomic<bool> run_{true};
    std::thread thread_;
};

int real_time_rolls_the_warm_up_and_records_from_the_start() {
    Rig r;
    CHECK(make_rig(r, "bounce_range_t7"));
    std::string err;
    BounceResult whole_res;
    api::BounceOptions o = float_options();
    o.name = "Whole";
    CHECK_SAYS(bounce(r, o, whole_res, err), err);
    std::vector<float> whole;
    int64_t whole_frames = 0;
    CHECK(read_stereo(r.dir + "/" + whole_res.relative_path, whole, whole_frames));

    r.session->reader().start();
    PlaybackController ctl(*r.session);
    CHECK(ctl.show(r.doc->current(), err));
    CHECK(ctl.settle(5.0));
    ctl.apply_mix(r.doc->current());
    RealTimeBounce rt(*r.session, ctl);
    o.mode = api::BounceMode::RealTime;
    o.name = "Live";
    o.start = 30011;   // off a block boundary: the tap cuts to the frame
    o.end = o.start + kRate / 2;
    o.preroll = kRate / 4;
    BounceResult res;
    bool cancelled = false;
    {
        Driver audio(*r.session);
        CHECK_SAYS(rt.start(r.doc->current(), r.dir, o, err), err);
        bool ended = false;
        // Bounded by wall time, generously: a sanitizer build is slow.
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(120);
        while (!ended && std::chrono::steady_clock::now() < until) {
            ctl.pump();
            ended = rt.poll(res, err, cancelled);
            if (!ended) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        CHECK_SAYS(ended, err);
    }
    CHECK_SAYS(err.empty(), err);
    CHECK(!cancelled);
    CHECK(res.frames == kRate / 2);
    std::vector<float> d;
    int64_t frames = 0;
    CHECK(read_stereo(r.dir + "/" + res.relative_path, d, frames));
    CHECK(frames == kRate / 2);
    // Sample for sample the offline mix of the same frames, within the
    // live path's rounding: the first frame is `start`, not the warm-up's.
    for (int64_t i = 0; i < frames; ++i) {
        const float want = whole[static_cast<std::size_t>(2 * (30011 + i))];
        if (std::fabs(d[static_cast<std::size_t>(2 * i)] - want) > 2e-3f) {
            std::fprintf(stderr, "frame %lld: %f, want %f\n", static_cast<long long>(i),
                         d[static_cast<std::size_t>(2 * i)], want);
            return 1;
        }
    }
    WavReader rd;
    CHECK(rd.open(r.dir + "/" + res.relative_path, err));
    CHECK(rd.time_reference() == 30011);
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    failures += a_range_is_a_cut_of_the_whole_bounce_whatever_the_warm_up();
    failures += a_tail_past_the_last_region_is_written_as_asked();
    failures += empty_ranges_are_refused_and_leave_no_file();
    failures += the_name_carries_a_file_safe_stamp();
    failures += stems_of_a_range_have_its_length_and_stamp();
    failures += a_missing_source_refuses_only_where_the_render_reaches();
    failures += the_tap_keeps_frames_from_the_start_only();
    failures += real_time_rolls_the_warm_up_and_records_from_the_start();
    if (failures == 0) std::printf("bounce range: all passed\n");
    return failures == 0 ? 0 : 1;
}
