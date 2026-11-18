// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session run over two interfaces (ADR-0289; plan drivers.multi_interface
// S4), on FakeDeviceSet stepped period by period: no thread of the test's
// own, no clock. Arming waits for the follower's lock; a follower unplugged
// mid-take leaves its tracks silent from the period it went and the take
// kept, with the loss reported once by interface; the master unplugged stops
// the transport with every take closed and kept; alignment hands the shared
// round trip to the session's input latency; the period allocates nothing.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "sonora/device_set_host.h"
#include "sonora/fake_device_set.h"
#include "sonora/session.h"
#include "sonora/wav_reader.h"

namespace {
thread_local bool t_counting = false;
std::atomic<uint64_t> t_allocations{0};
}  // namespace

void* operator new(std::size_t n) {
    if (t_counting) t_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using sonora::DeviceSetHost;
using sonora::InterfaceMap;
using sonora::Session;
using sonora::backend::FakeDeviceSet;
using sonora::backend::FakeDeviceSpec;

constexpr uint32_t kRate = 48000;
constexpr uint32_t kPeriod = 128;
const std::string kDir = "test_device_set_host_session";
// Probe order puts B first; A still is Interface 1, the master.
const char* const kA = "SER-A\x01" "1-1:1.0";
const char* const kB = "SER-B\x01" "1-2:1.0";

FakeDeviceSpec spec(const char* key, uint32_t in_latency, uint32_t out_latency,
                    uint64_t unplug_at, bool constant) {
    FakeDeviceSpec s;
    s.info.id.unit_key = key;
    s.info.in_channels = 2;
    s.info.out_channels = 2;
    s.info.sample_rate = kRate;
    s.info.reported_in_latency = in_latency;
    s.info.reported_out_latency = out_latency;
    s.in_latency = in_latency;
    s.out_latency = out_latency;
    s.unplug_at = unplug_at;
    // A click on every frame: a capture that is 1.0 throughout.
    if (constant) {
        for (uint64_t f = 0; f < 400000; ++f) s.clicks.push_back(f);
    }
    return s;
}

sonora::clock_domain::ServoConfig quick_lock() {
    sonora::clock_domain::ServoConfig c;
    c.lock_min_periods = 32;
    c.lock_hold_periods = 16;
    return c;
}

std::unique_ptr<Session> make_session() {
    sonora::SessionConfig cfg;
    cfg.dir = kDir;
    cfg.track_count = 2;
    // The test steps faster than real time: the ring holds a whole take, so
    // the disk thread never has to keep up with the stepping.
    cfg.ring_seconds = 10.0;
    cfg.playback.chunk_frames = 256;
    cfg.playback.window_seconds = 0.02;
    cfg.playback.pool_chunks = 64;
    cfg.playback.max_block_frames = kPeriod;
    cfg.playback.max_segments = 16;
    cfg.playback.device_pad_inputs = 4;
    cfg.playback.device_pad_outputs = 4;
    cfg.playback.max_device_pad_frames = 4096;
    auto s = std::make_unique<Session>(cfg);
    s->create_dirs();
    return s;
}

struct Rig {
    Rig(uint64_t master_unplug, uint64_t follower_unplug)
        : set({spec(kB, 300, 50, follower_unplug, true), spec(kA, 100, 120, master_unplug, false)},
              kPeriod),
          session(make_session()),
          host(set, *session) {
        std::string why;
        ok = host.open(InterfaceMap(set.enumerate()), kRate, kPeriod, quick_lock(), why);
        if (!ok) std::fprintf(stderr, "  open: %s\n", why.c_str());
    }
    bool step_until_armable(uint32_t limit) {
        for (uint32_t k = 0; k < limit; ++k) {
            if (host.arm_refusal().empty()) return true;
            set.step();
        }
        return host.arm_refusal().empty();
    }
    // Track 0 on Interface 1's input 1, track 1 on Interface 2's input 1.
    bool start_take(std::string& why) {
        session->disk().start();
        session->tracks()[0]->set_input(0);
        session->tracks()[1]->set_input(2);
        session->tracks()[0]->set_rec_armed(true);
        session->tracks()[1]->set_rec_armed(true);
        origin = set.frames(0);
        return session->start_recording(1, &why);
    }
    FakeDeviceSet set;
    std::unique_ptr<Session> session;
    DeviceSetHost host;
    bool ok = false;
    uint64_t origin = 0;
};

bool read_wav(const std::string& path, std::vector<float>& out) {
    sonora::WavReader r;
    std::string error;
    if (!r.open(path, error) || r.channels() != 1) return false;
    out.assign(static_cast<std::size_t>(r.frames()), 0.0f);
    return r.read(0, r.frames(), out.data()) == r.frames();
}

int test_arming_waits_for_lock() {
    Rig r(UINT64_MAX, UINT64_MAX);
    CHECK(r.ok);
    // The map numbered by key: A (probed second) is Interface 1, the master.
    CHECK(r.host.map().interfaces()[0].unit_key == kA && r.host.map().master() == 0);
    const std::string refused = r.host.arm_refusal();
    CHECK(refused == "cannot record: Interface 2 is not locked to the clock master yet");
    bool asked = false;
    const sonora::MayRecord gate = r.host.gate_record([&asked](std::string&) {
        asked = true;
        return true;
    });
    const sonora::MayArm arm = r.host.gate_arm(nullptr);
    std::string why;
    CHECK(!gate(why) && why == refused && !asked);
    CHECK(!arm(1, why) && why == refused);
    CHECK(r.step_until_armable(5000));
    CHECK(gate(why) && asked);
    CHECK(arm(1, why));
    return 0;
}

int test_follower_unplugged_mid_take() {
    constexpr uint64_t kUnplug = kPeriod * 900;
    Rig r(UINT64_MAX, kUnplug);
    CHECK(r.ok);
    CHECK(r.step_until_armable(5000));
    for (int k = 0; k < 200; ++k) r.set.step();
    std::string why;
    CHECK(r.start_take(why));
    std::vector<sonora::DeviceLoss> losses;
    t_allocations.store(0);
    for (int k = 0; k < 2000 && losses.empty(); ++k) {
        t_counting = true;
        const bool stepped = r.set.step();
        t_counting = false;
        CHECK(stepped);
        losses = r.host.poll();
    }
    CHECK(losses.size() == 1);
    const sonora::DeviceLoss loss = losses[0];
    CHECK(!loss.master && loss.number == 2);
    CHECK(loss.frame > r.origin);
    CHECK(DeviceSetHost::loss_notice(loss, kRate).find("Interface 2 lost at 00:00:0") == 0);
    // The transport keeps running on the master.
    for (int k = 0; k < 100; ++k) {
        t_counting = true;
        const bool stepped = r.set.step();
        t_counting = false;
        CHECK(stepped);
    }
    CHECK(t_allocations.load() == 0);
    CHECK(r.host.poll().empty());
    CHECK(r.session->transport().state() == sonora::TransportState::Recording);
    const uint64_t end = r.set.frames(0);
    CHECK(r.session->stop(&why));
    const std::vector<Session::ClosedTake> closed = r.session->closed_takes();
    CHECK(closed.size() == 1 && closed[0].files.size() == 2);
    std::vector<float> master_track, follower_track;
    for (const auto& f : closed[0].files) {
        CHECK(f.failure.empty());
        const bool first = f.path.find("Audio 1_") != std::string::npos;
        CHECK(read_wav(f.path, first ? master_track : follower_track));
    }
    // Both files run to the stop: the take is whole, the follower's silent
    // from the period it was lost.
    CHECK(follower_track.size() == master_track.size());
    // The take's last frame is the last master period run; its first is
    // where the session started capturing, at most a period after origin.
    CHECK(master_track.size() <= end - r.origin && master_track.size() + kPeriod >= end - r.origin);
    const uint64_t first = end - master_track.size();
    std::fprintf(stderr, "  take %zu frames from %llu, follower lost at %llu\n",
                 master_track.size(), static_cast<unsigned long long>(first),
                 static_cast<unsigned long long>(loss.frame));
    CHECK(loss.frame > first);
    const std::size_t lost = static_cast<std::size_t>(loss.frame - first);
    CHECK(lost < follower_track.size() && follower_track.size() - lost >= 100 * kPeriod);
    std::size_t heard = 0;
    for (std::size_t j = 0; j < lost; ++j) heard += follower_track[j] > 0.5f ? 1 : 0;
    CHECK(heard > lost / 2);
    for (std::size_t j = lost; j < follower_track.size(); ++j) {
        if (follower_track[j] != 0.0f) {
            std::fprintf(stderr, "  frame %zu after the loss at %zu: %g\n", j, lost,
                         follower_track[j]);
            return 1;
        }
    }
    return 0;
}

int test_master_unplugged_keeps_the_take() {
    constexpr uint64_t kUnplug = kPeriod * 3000;
    Rig r(kUnplug, UINT64_MAX);
    CHECK(r.ok);
    CHECK(r.step_until_armable(2000));
    std::string why;
    CHECK(r.start_take(why));
    int periods = 0;
    while (r.set.step()) CHECK(++periods < 5000);
    CHECK(r.set.fatal());
    const std::vector<sonora::DeviceLoss> losses = r.host.poll();
    CHECK(losses.size() == 1 && losses[0].master && losses[0].number == 1);
    CHECK(DeviceSetHost::loss_notice(losses[0], kRate).find("the clock master, is gone") !=
          std::string::npos);
    CHECK(r.host.poll().empty());
    CHECK(r.host.stop_after_master_loss(why));
    CHECK(r.session->transport().state() == sonora::TransportState::Stopped);
    const std::vector<Session::ClosedTake> closed = r.session->closed_takes();
    CHECK(closed.size() == 1 && closed[0].files.size() == 2);
    for (const auto& f : closed[0].files) {
        CHECK(f.failure.empty());
        std::fprintf(stderr, "  %s: %llu frames, %llu run since the take started\n",
                     f.path.c_str(), static_cast<unsigned long long>(f.frames),
                     static_cast<unsigned long long>(kUnplug - r.origin));
        CHECK(f.frames <= kUnplug - r.origin && f.frames + kPeriod >= kUnplug - r.origin);
    }
    return 0;
}

int test_alignment_sets_the_round_trip() {
    Rig r(UINT64_MAX, UINT64_MAX);
    CHECK(r.ok);
    const std::vector<sonora::DeviceLatency> lat = r.host.latencies({});
    CHECK(lat.size() == 2);
    CHECK(lat[0].input_frames == 100 && lat[0].output_frames == 120 && lat[0].domain_frames == 0);
    CHECK(lat[1].input_frames == 300 && lat[1].domain_frames > 0 && lat[1].first_input == 2);
    std::string why;
    CHECK(r.host.align({}, nullptr, why));
    const sonora::DeviceAlignment a = sonora::align_devices(lat.data(), 2, 0, 4096);
    CHECK(r.session->input_latency() == a.record_latency);
    const uint32_t d = lat[1].domain_frames;
    const uint32_t in_path = 300 + d > 100 ? 300 + d : 100;
    const uint32_t out_path = 50 + d > 120 ? 50 + d : 120;
    CHECK(a.record_latency == in_path + out_path);
    // A loopback measurement wins over the driver's report.
    CHECK(r.host.align({{kA, 2000, 120}}, nullptr, why));
    CHECK(r.session->input_latency() > a.record_latency);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    const auto run = [&failed](int (*test)()) {
        std::filesystem::remove_all(kDir);
        failed += test();
    };
    run(test_arming_waits_for_lock);
    run(test_follower_unplugged_mid_take);
    run(test_master_unplugged_keeps_the_take);
    run(test_alignment_sets_the_round_trip);
    std::filesystem::remove_all(kDir);
    if (failed == 0) std::printf("device set host: all passed\n");
    return failed == 0 ? 0 : 1;
}
