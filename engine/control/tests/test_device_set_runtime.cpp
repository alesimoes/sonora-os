// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device set as the engine runs it (ADR-0289; plan drivers.multi_interface
// S5), on FakeDeviceSet stepped period by period: no thread, no clock.
//  - ADR-0125's pin: a follower on the master's locked external source is
//    a copy; anything less keeps the servo;
//  - a follower's outputs reach the device, delayed by exactly the domain's
//    latency on a shared clock, with nothing allocated in the period;
//  - MultiDeviceBackend shows every interface as one device's ports and a
//    follower's loss as its inputs disconnected, the master's as fatal;
//  - DeviceSetControl answers devices.*, lists the tracks of a missing unit
//    and turns a loss into a held notice and the report's `lost`.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "sonora/api/device_set.h"
#include "sonora/command.h"
#include "sonora/device_clock_pin.h"
#include "sonora/device_set_control.h"
#include "sonora/device_set_host.h"
#include "sonora/fake_device_set.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/multi_device_backend.h"
#include "sonora/session.h"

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

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            return 1;                                                              \
        }                                                                          \
    } while (0)

namespace {

using sonora::DeviceClock;
using sonora::DeviceSetHost;
using sonora::InterfaceMap;
using sonora::backend::AudioBlock;
using sonora::backend::FakeDeviceSet;
using sonora::backend::FakeDeviceSpec;

constexpr uint32_t kRate = 48000;
constexpr uint32_t kPeriod = 128;
const char* const kA = "SER-A@1-1:1.0";
const char* const kB = "SER-B@1-2:1.0";

FakeDeviceSpec spec(const char* key, uint32_t out_latency, uint64_t unplug_at = UINT64_MAX) {
    FakeDeviceSpec s;
    s.info.id.unit_key = key;
    s.info.in_channels = 2;
    s.info.out_channels = 2;
    s.info.sample_rate = kRate;
    s.info.reported_in_latency = 64;
    s.info.reported_out_latency = out_latency;
    s.out_latency = out_latency;
    s.unplug_at = unplug_at;
    return s;
}

std::unique_ptr<sonora::Session> make_session(const std::string& dir) {
    sonora::SessionConfig cfg;
    cfg.dir = dir;
    cfg.track_count = 2;
    cfg.ring_seconds = 2.0;
    cfg.playback.chunk_frames = 256;
    cfg.playback.window_seconds = 0.02;
    cfg.playback.pool_chunks = 64;
    cfg.playback.max_block_frames = kPeriod;
    cfg.playback.max_segments = 16;
    cfg.playback.device_pad_inputs = 4;
    cfg.playback.device_pad_outputs = 4;
    cfg.playback.max_device_pad_frames = 4096;
    return std::make_unique<sonora::Session>(cfg);
}

// Writes one click at master frame `at` on flat output `output`; nothing else.
class Clicker final : public sonora::backend::ProcessCallback {
public:
    Clicker(uint64_t at, uint32_t output) : at_(at), output_(output) {}
    void process(const AudioBlock& b) noexcept SONORA_RT override {
        for (uint32_t c = 0; c < b.output_count; ++c) {
            for (uint32_t f = 0; f < b.nframes; ++f) {
                b.outputs[c][f] = (c == output_ && b.frame_time + f == at_) ? 1.0f : 0.0f;
            }
        }
    }

private:
    const uint64_t at_;
    const uint32_t output_;
};

struct Rig {
    explicit Rig(uint64_t follower_unplug = UINT64_MAX, uint64_t master_unplug = UINT64_MAX)
        : set({spec(kB, 40, follower_unplug), spec(kA, 10, master_unplug)}, kPeriod),
          session(make_session("test_device_set_runtime_session")),
          host(set, *session) {}
    FakeDeviceSet set;
    std::unique_ptr<sonora::Session> session;
    DeviceSetHost host;
};

int test_shares_clock() {
    const DeviceClock word{true, 3, true};
    CHECK(sonora::shares_clock(word, word));
    CHECK(!sonora::shares_clock(word, DeviceClock{true, 1, true}));    // another input
    CHECK(!sonora::shares_clock(word, DeviceClock{true, 3, false}));   // not locked
    CHECK(!sonora::shares_clock(DeviceClock{false, 3, true}, word));   // master internal
    CHECK(!sonora::shares_clock(DeviceClock{}, DeviceClock{}));        // both internal

    Rig r;
    std::string why;
    CHECK(r.host.open(InterfaceMap(r.set.enumerate()), kRate, kPeriod, {}, why));
    r.host.apply_clocks({word});   // wrong length: nothing changes
    r.set.step();
    CHECK(r.host.domain()->follower(0).lock_state() != sonora::clock_domain::LockState::Pinned);
    r.host.apply_clocks({word, word});
    r.set.step();
    CHECK(r.host.domain()->follower(0).lock_state() == sonora::clock_domain::LockState::Pinned);
    CHECK(r.host.arm_refusal().empty());
    r.host.apply_clocks({word, DeviceClock{true, 1, true}});
    r.set.step();
    CHECK(r.host.domain()->follower(0).lock_state() != sonora::clock_domain::LockState::Pinned);
    return 0;
}

int test_follower_outputs_reach_the_device() {
    Rig r;
    std::string why;
    const InterfaceMap map(r.set.enumerate());
    // Interface 2 (kB) is the follower; its first output in the flat block.
    const uint32_t out = map.interfaces()[1].first_output;
    const uint64_t at = 40 * kPeriod + 17;
    Clicker clicker(at, out);
    r.host.set_downstream(&clicker);
    CHECK(r.host.open(map, kRate, kPeriod, {}, why));
    const DeviceClock word{true, 3, true};
    r.host.apply_clocks({word, word});
    t_allocations.store(0);
    for (int k = 0; k < 200; ++k) {
        t_counting = true;
        const bool stepped = r.set.step();
        t_counting = false;
        CHECK(stepped);
    }
    CHECK(t_allocations.load() == 0);
    const uint32_t latency = r.host.domain()->output(0)->latency_frames();
    std::printf("follower click heard at %llu (sent %llu, domain %u, device out 40)\n",
                static_cast<unsigned long long>(r.set.first_heard(1)),
                static_cast<unsigned long long>(at), latency);
    CHECK(r.set.first_heard(1) == at + latency + 40);
    // The master heard nothing: the click was the follower's alone.
    CHECK(r.set.first_heard(0) == UINT64_MAX);
    CHECK(r.host.domain()->output(0)->overruns() == 0);
    CHECK(r.host.domain()->output(0)->underruns() == 0);
    return 0;
}

int test_backend_over_the_set() {
    constexpr uint64_t kGone = 300 * kPeriod;
    Rig r(kGone);
    sonora::MultiDeviceBackend audio(r.host, kPeriod);
    const auto ports = audio.physical_capture_ports();
    CHECK(ports.size() == 4);
    CHECK(ports[3].device == sonora::kMultiDeviceName && ports[3].channel == 3);
    sonora::backend::BackendConfig cfg{"sonora", 2, 2, kRate, ""};
    std::string why;
    CHECK(audio.open(cfg, *r.session, why));
    CHECK(audio.activate(why));
    CHECK(audio.capture_device() == sonora::kMultiDeviceName);
    CHECK(audio.connected_input_count() == 4);
    CHECK(audio.input_connected(3));
    CHECK(!audio.choose_capture_device("anything"));
    CHECK(audio.reported_latency() == 64 + 10);   // the master's (kA)
    for (int k = 0; k < 400; ++k) r.set.step();
    CHECK(audio.buffer_frames() == kPeriod);
    // The follower is gone: its inputs disconnected, the engine runs on.
    CHECK(audio.connected_input_count() == 2);
    CHECK(audio.input_connected(1) && !audio.input_connected(2) && !audio.input_connected(3));
    CHECK(!audio.fatal());
    audio.deactivate();
    CHECK(!r.host.is_open());
    CHECK(audio.connected_input_count() == 0);
    return 0;
}

int test_master_loss_is_fatal() {
    Rig r(UINT64_MAX, 50 * kPeriod);
    sonora::MultiDeviceBackend audio(r.host, kPeriod);
    sonora::backend::BackendConfig cfg{"sonora", 2, 2, kRate, ""};
    std::string why;
    CHECK(audio.open(cfg, *r.session, why));
    for (int k = 0; k < 100; ++k) r.set.step();
    CHECK(audio.fatal());
    CHECK(!audio.fatal_reason().empty());
    return 0;
}

int test_control_answers_and_reports() {
    constexpr uint64_t kGone = 200 * kPeriod;
    Rig r(kGone);
    std::string why;
    CHECK(r.host.open(InterfaceMap(r.set.enumerate()), kRate, kPeriod, {}, why));
    // One track on a unit that is not here.
    sonora::model::History doc{sonora::model::new_session(sonora::model::SessionSettings{})};
    sonora::model::AddTrack op;
    op.track = 100;
    op.playlist = 101;
    op.name = "Gtr";
    op.playlist_name = "Gtr.01";
    op.mix.input.push_back(0);
    op.mix.input_unit = "SER-C@1-3:1.0";
    CHECK(doc.apply(op, why));

    std::vector<sonora::api::EngineEvent> posted;
    sonora::DeviceSetControl::Deps deps;
    deps.post = [&posted](const sonora::api::EngineEvent& e) { posted.push_back(e); };
    deps.snapshot = [&doc]() { return doc.current(); };
    sonora::DeviceSetControl control(r.host, std::move(deps));
    sonora::CommandRegistry registry;
    control.install(registry);
    control.announce();
    CHECK(!posted.empty() && posted.back().kind == sonora::api::EventKind::DeviceSet);

    sonora::api::DeviceSetReport rep = control.report();
    CHECK(rep.interfaces.size() == 2);
    CHECK(rep.interfaces[0].unit_key == kA && rep.interfaces[0].master);
    CHECK(rep.interfaces[1].display_index == 2 && !rep.interfaces[1].master);
    CHECK(rep.interfaces[1].out_latency == 40 && !rep.interfaces[1].latency_measured);
    CHECK(rep.unassigned.size() == 1);
    CHECK(rep.unassigned[0].unit_key == "SER-C@1-3:1.0" && rep.unassigned[0].display_index == 0);
    CHECK(rep.unassigned[0].tracks == std::vector<uint64_t>{100});
    // What the event carries decodes back to the report.
    sonora::api::DeviceSetReport decoded;
    CHECK(sonora::api::decode_device_set(posted.back().text, decoded, why));
    CHECK(decoded == rep);

    sonora::CommandContext ctx;
    ctx.argument = "SER-Z";
    CHECK(registry.dispatch(sonora::api::kCommandSetMasterDevice, ctx, why) !=
          sonora::DispatchResult::Ok);
    CHECK(control.report().refused == "that interface is not open");
    CHECK(registry.dispatch(sonora::api::kCommandListDevices, sonora::CommandContext{}, why) ==
          sonora::DispatchResult::Ok);
    CHECK(control.report().refused.empty());
    CHECK(registry.dispatch(sonora::api::kCommandMeasureDeviceLatency, ctx, why) !=
          sonora::DispatchResult::Ok);
    CHECK(control.report().refused.find("not available yet") != std::string::npos);

    // The master it already is: accepted, nothing reopened. (Moving it
    // reopens the set, which the stepped fake cannot; AlsaDeviceSet's test
    // opens a set again with the roles swapped.)
    ctx.argument = kA;
    CHECK(registry.dispatch(sonora::api::kCommandSetMasterDevice, ctx, why) ==
          sonora::DispatchResult::Ok);
    CHECK(control.report().refused.empty());

    // Interface 2 goes: a held notice, and `lost` names it.
    const std::size_t before = posted.size();
    for (int k = 0; k < 400 && control.report().lost.empty(); ++k) {
        r.set.step();
        control.follow(static_cast<uint64_t>(k) * 1000);
    }
    rep = control.report();
    CHECK(rep.lost.size() == 1);
    CHECK(rep.lost[0].display_index == 2 && !rep.lost[0].master);
    bool noticed = false;
    for (std::size_t i = before; i < posted.size(); ++i) {
        noticed = noticed || (posted[i].kind == sonora::api::EventKind::Notice &&
                              posted[i].text.find("Interface 2 lost at") == 0);
    }
    CHECK(noticed);
    return 0;
}

}  // namespace

int main() {
    if (test_shares_clock() != 0) return 1;
    if (test_follower_outputs_reach_the_device() != 0) return 1;
    if (test_backend_over_the_set() != 0) return 1;
    if (test_master_loss_is_fatal() != 0) return 1;
    if (test_control_answers_and_reports() != 0) return 1;
    std::printf("device_set_runtime: ok\n");
    return 0;
}
