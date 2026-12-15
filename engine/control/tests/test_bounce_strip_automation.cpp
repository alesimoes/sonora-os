// SPDX-License-Identifier: GPL-3.0-or-later
//
// An aux return's volume lane live and in the offline bounce (ADR-0027
// §10): a track routed to a bus whose lane is -12 dB over [2 s, 4 s) is
// 12 +- 0.05 dB down there and unchanged elsewhere, offline; and the same
// document played live through PlaybackController, at another block size,
// gives the offline file's samples within 1e-6 over that range. The lane
// is read on the timeline's 32-frame grid, so the block size cannot change
// a sample.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "sonora/bounce.h"
#include "sonora/closed_take.h"
#include "sonora/model/operations.h"
#include "sonora/playback_controller.h"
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
namespace fs = std::filesystem;

constexpr uint32_t kRate = 48000;
constexpr int64_t kLength = 5 * 48000;
constexpr model::Id kBus = 9000;
// The section 3 example of the plan: -12 dB between 2 s and 4 s, each edge
// a 96-frame ramp.
const std::vector<model::AutomationPoint> kDip = {
    {95904, 0.0f}, {96000, -12.0f}, {192000, -12.0f}, {192096, 0.0f}};

float sine_at(int64_t i) {
    return 0.1f * std::sin(2.0f * 3.14159265f * static_cast<float>(i % 48) / 48.0f);
}

SessionConfig config(const std::string& dir) {
    SessionConfig cfg;
    cfg.dir = dir;
    cfg.track_count = 1;
    cfg.ring_seconds = 0.1;
    cfg.sample_rate = kRate;
    return cfg;
}

struct Rig {
    std::string dir;
    std::unique_ptr<Session> session;
    std::unique_ptr<model::Document> doc;
};

bool apply(Rig& r, const model::Operation& op) {
    model::ReplicationUpdate u;
    std::string err;
    if (r.doc->apply(op, u, err)) return true;
    std::fprintf(stderr, "  refused: %s\n", err.c_str());
    return false;
}

// One track playing a sine into an aux bus, the bus to the Master.
bool make_rig(Rig& r, const std::string& name, bool lane) {
    r.dir = (fs::temp_directory_path() / ("sonora_strip_auto_" + name)).string();
    fs::remove_all(r.dir);
    r.session = std::make_unique<Session>(config(r.dir));
    if (!r.session->create_dirs()) return false;
    r.doc = std::make_unique<model::Document>(engine_document(*r.session));
    WavWriter w;
    if (!w.open(r.dir + "/Audio Files/s.wav", kRate, 1, WavWriter::Format::Float32, 0)) return false;
    std::vector<float> data(static_cast<std::size_t>(kLength));
    for (int64_t i = 0; i < kLength; ++i) data[static_cast<std::size_t>(i)] = sine_at(i);
    if (!w.write(data.data(), data.size()) || !w.close()) return false;
    const model::TrackEdit& t = *r.doc->current().edit->tracks[0];
    model::AddSource add;
    add.source.id = r.doc->current().next_id;
    add.source.path = "Audio Files/s.wav";
    add.source.channels = 1;
    add.source.length = kLength;
    add.source.format = model::AudioFormat::Float32;
    if (!apply(r, add)) return false;
    model::PlaceRegion p;
    p.playlist = t.active_playlist;
    p.region.id = r.doc->current().next_id;
    p.region.name = "r";
    p.region.position = 0;
    p.region.length = kLength;
    p.region.channels.push_back({add.source.id, 0});
    p.split_right_id = p.region.id + 100;
    if (!apply(r, p)) return false;
    if (!apply(r, model::AddBus{kBus, "Drums Aux", model::BusMix{}})) return false;
    if (!apply(r, model::SetOutput{t.id, kBus})) return false;
    if (!lane) return true;
    model::EditAutomation e;
    e.track = kBus;
    e.param = model::AutomationParam::Volume;
    e.from = 0;
    e.to = model::kMaxInteger;
    e.points = kDip;
    return apply(r, e);
}

bool bounce(Rig& r, std::vector<float>& left) {
    api::BounceOptions o;
    o.format = api::BounceFormat::Float32;
    o.name = "Strip";
    BounceHooks hooks;
    BounceResult res;
    std::string err;
    if (!bounce_offline(r.doc->current(), r.dir, o, hooks, res, err)) {
        std::fprintf(stderr, "  bounce: %s\n", err.c_str());
        return false;
    }
    WavReader rd;
    if (!rd.open(r.dir + "/" + res.relative_path, err) || rd.channels() != 2) return false;
    std::vector<float> d(static_cast<std::size_t>(rd.frames()) * 2);
    if (rd.read(0, rd.frames(), d.data()) != rd.frames()) return false;
    left.resize(static_cast<std::size_t>(rd.frames()));
    for (std::size_t i = 0; i < left.size(); ++i) left[i] = d[2 * i];
    return true;
}

// The same document played by the session itself, 100 frames a callback
// (the bounce plays 256): out[f] is the left output at timeline frame f,
// kept only from callbacks that rolled from end to end.
bool play_live(Rig& r, std::vector<float>& out, std::vector<char>& have) {
    Session& s = *r.session;
    PlaybackController ctl(s);
    std::string err;
    if (!ctl.show(r.doc->current(), err) || !ctl.settle(30.0)) return false;
    ctl.apply_mix(r.doc->current());
    if (!ctl.locate(0, err)) return false;
    ctl.play();
    constexpr uint32_t kN = 100;
    std::vector<float> l(kN), rr(kN);
    float* outs[2] = {l.data(), rr.data()};
    backend::AudioBlock b{};
    b.outputs = outs;
    b.output_count = 2;
    b.nframes = kN;
    out.assign(static_cast<std::size_t>(kLength), 0.0f);
    have.assign(static_cast<std::size_t>(kLength), 0);
    // Progress-bounded: every callback either rolls 100 frames or is one
    // of the few the roll waits on; ten times the length is far past both.
    for (int64_t k = 0; k < 10 * kLength / kN; ++k) {
        ctl.pump();
        s.reader().run_pass();
        const bool before = s.transport().state() == TransportState::Rolling;
        const uint64_t at = s.transport().playhead();
        s.process(b);
        const bool rolled = before && s.transport().state() == TransportState::Rolling &&
                            s.transport().playhead() == at + kN;
        if (rolled && at + kN <= static_cast<uint64_t>(kLength)) {
            for (uint32_t i = 0; i < kN; ++i) {
                out[static_cast<std::size_t>(at + i)] = l[i];
                have[static_cast<std::size_t>(at + i)] = 1;
            }
        }
        if (at >= 200000) break;
    }
    ctl.stop();
    return true;
}

double rms(const std::vector<float>& v, int64_t from, int64_t to) {
    double sum = 0.0;
    for (int64_t f = from; f < to; ++f) sum += static_cast<double>(v[f]) * v[f];
    return std::sqrt(sum / static_cast<double>(to - from));
}

int test_bus_lane_offline_and_live() {
    Rig plain;
    Rig dipped;
    CHECK(make_rig(plain, "plain", false));
    CHECK(make_rig(dipped, "dip", true));
    std::vector<float> a;
    std::vector<float> b;
    CHECK(bounce(plain, a));
    CHECK(bounce(dipped, b));
    CHECK(a.size() == static_cast<std::size_t>(kLength) && b.size() == a.size());
    const double diff = 20.0 * std::log10(rms(b, 96128, 191872) / rms(a, 96128, 191872));
    std::printf("  offline: %.4f dB over [2 s, 4 s)\n", diff);
    CHECK(std::fabs(diff + 12.0) <= 0.05);
    for (int64_t f = 512; f < 95872; ++f) CHECK(std::fabs(b[f] - a[f]) <= 1e-6f);
    for (int64_t f = 192128; f < kLength; ++f) CHECK(std::fabs(b[f] - a[f]) <= 1e-6f);

    std::vector<float> live;
    std::vector<char> have;
    CHECK(play_live(dipped, live, have));
    int64_t compared = 0;
    for (int64_t f = 96000; f < 192000; ++f) {
        if (have[f] == 0) continue;
        if (std::fabs(live[f] - b[f]) > 1e-6f) {
            std::fprintf(stderr, "  frame %lld: live %.8f, offline %.8f\n",
                         static_cast<long long>(f), static_cast<double>(live[f]),
                         static_cast<double>(b[f]));
            return 1;
        }
        ++compared;
    }
    std::printf("  live == offline over %lld frames\n", static_cast<long long>(compared));
    CHECK(compared > 90000);
    return 0;
}

// Write on the return (ADR-0027 §3, §10): the bounce treats the return's
// lane as it treats a track's in Write, so the dip on the return in Write
// and the same dip on the track in Write give the same file.
int test_write_mode_bus_as_track() {
    Rig bus;
    Rig track;
    CHECK(make_rig(bus, "write_bus", true));
    CHECK(make_rig(track, "write_track", false));
    model::BusMix bm = *bus.doc->current().mix.find_bus(kBus);
    bm.automation = model::AutomationMode::Write;
    CHECK(apply(bus, model::SetBusMix{bm}));
    const model::Id id = track.doc->current().edit->tracks[0]->id;
    model::EditAutomation e;
    e.track = id;
    e.param = model::AutomationParam::Volume;
    e.from = 0;
    e.to = model::kMaxInteger;
    e.points = kDip;
    CHECK(apply(track, e));
    model::TrackMix tm = *track.doc->current().mix.find(id);
    tm.automation = model::AutomationMode::Write;
    CHECK(apply(track, model::SetMix{tm}));
    std::vector<float> a;
    std::vector<float> b;
    CHECK(bounce(bus, a));
    CHECK(bounce(track, b));
    CHECK(a.size() == static_cast<std::size_t>(kLength) && b.size() == a.size());
    CHECK(rms(a, 96128, 191872) > 0.001);
    std::printf("  write: return %.4f, track %.4f rms over [2 s, 4 s)\n", rms(a, 96128, 191872),
                rms(b, 96128, 191872));
    // Past the first callbacks' crossfade from the fader's start.
    for (int64_t f = 512; f < kLength; ++f) CHECK(std::fabs(a[f] - b[f]) <= 1e-6f);
    return 0;
}

}  // namespace

int main() {
    if (test_bus_lane_offline_and_live() != 0 || test_write_mode_bus_as_track() != 0) {
        std::fprintf(stderr, "bounce_strip_automation: failed\n");
        return 1;
    }
    std::printf("bounce_strip_automation: passed\n");
    return 0;
}
