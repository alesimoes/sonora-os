// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device set contract (ADR-0289) on its fake: devices numbered by unit
// key whatever the probe order; the shared refusals of a set that cannot
// open; a follower's clock exact to the frame after a long drift; jitter
// that moves callbacks but not the clock; a click and a played sample
// landing exactly their latency late; a follower unplugged mid-run while the
// master goes on, and a master unplugged ending the run; an xrun dropping a
// period; and step() allocating nothing.
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

#include "sonora/audio_device_set.h"
#include "sonora/fake_device_set.h"

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

namespace {
std::atomic<long> g_allocations{0};
}  // namespace

void* operator new(std::size_t n) {
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace sonora::backend;

constexpr uint32_t kRate = 48000;
constexpr uint32_t kPeriod = 128;

FakeDeviceSpec unit(const std::string& key, uint32_t ins = 18, uint32_t outs = 20) {
    FakeDeviceSpec s;
    s.info.id.unit_key = key;
    s.info.in_channels = ins;
    s.info.out_channels = outs;
    s.info.sample_rate = kRate;
    return s;
}

DeviceSetConfig config(const std::string& master, std::vector<std::string> followers) {
    DeviceSetConfig c;
    c.client_name = "test";
    c.required_rate = kRate;
    c.master.unit_key = master;
    for (const std::string& f : followers) c.followers.push_back(DeviceId{f});
    return c;
}

// The master's callback: the absolute frame of the first click on every
// channel, and one sample played at a chosen frame.
struct Master final : ProcessCallback {
    uint64_t click_seen = UINT64_MAX;
    bool click_on_every_channel = false;
    uint64_t play_at = UINT64_MAX;
    uint64_t periods = 0;
    void process(const AudioBlock& b) noexcept SONORA_RT override {
        ++periods;
        for (uint32_t f = 0; f < b.nframes && click_seen == UINT64_MAX; ++f) {
            if (b.inputs[0][f] == 1.0f) {
                click_seen = b.frame_time + f;
                click_on_every_channel = true;
                for (uint32_t c = 0; c < b.input_count; ++c) {
                    click_on_every_channel = click_on_every_channel && b.inputs[c][f] == 1.0f;
                }
            }
        }
        if (play_at >= b.frame_time && play_at < b.frame_time + b.nframes) {
            b.outputs[1][play_at - b.frame_time] = 0.5f;
        }
    }
};

struct Follower final : DeviceStream {
    uint64_t periods = 0;
    uint64_t next_frame = 0;
    bool contiguous = true;
    void transfer(const AudioBlock& b) noexcept SONORA_RT override {
        contiguous = contiguous && b.frame_time == next_frame;
        next_frame = b.frame_time + b.nframes;
        ++periods;
    }
};

int test_enumerate_numbers_by_key() {
    FakeDeviceSet set({unit("usb-b"), unit("usb-c"), unit("usb-a")}, kPeriod);
    const std::vector<DeviceInfo> d = set.enumerate();
    CHECK(d.size() == 3);
    CHECK(d[0].id.unit_key == "usb-a" && d[0].display_index == 1);
    CHECK(d[1].id.unit_key == "usb-b" && d[1].display_index == 2);
    CHECK(d[2].id.unit_key == "usb-c" && d[2].display_index == 3);
    return 0;
}

int refused(const DeviceSetConfig& c, const std::string& why, std::size_t streams = SIZE_MAX) {
    FakeDeviceSpec slow = unit("usb-slow");
    slow.info.sample_rate = 44100;
    FakeDeviceSet set({unit("usb-a"), unit("usb-b"), slow}, kPeriod);
    Master m;
    Follower f;
    std::vector<DeviceStream*> s(streams == SIZE_MAX ? c.followers.size() : streams, &f);
    std::string error;
    CHECK(!set.open(c, m, s, error));
    if (error.find(why) == std::string::npos) std::fprintf(stderr, "  got: %s\n", error.c_str());
    CHECK(error.find(why) != std::string::npos);
    CHECK(set.device_count() == 0);
    return 0;
}

int test_open_refusals() {
    CHECK(refused(config("usb-a", {"usb-x"}), "\"usb-x\" is not present") == 0);
    CHECK(refused(config("usb-a", {"usb-a"}), "\"usb-a\" is named twice") == 0);
    CHECK(refused(config("usb-a", {"usb-slow"}), "Interface 3 runs at 44100 Hz") == 0);
    CHECK(refused(config("", {}), "never empty") == 0);
    CHECK(refused(config("usb-a", {"usb\tb"}), "no tab") == 0);
    CHECK(refused(config("usb-a", {"1", "2", "3", "4", "5", "6", "7", "8"}), "at most 8") == 0);
    CHECK(refused(config("usb-a", {"usb-b"}), "one stream per follower", 0) == 0);
    CHECK(unit_key_problem(std::string(kMaxUnitKeyBytes, 'k')).empty());
    CHECK(!unit_key_problem(std::string(kMaxUnitKeyBytes + 1, 'k')).empty());
    // alsa_card_unit()'s separator is a key byte like any other.
    CHECK(unit_key_problem(std::string("serial\x01" "1-3:1.0")).empty());
    return 0;
}

int test_drift_exact_to_the_frame() {
    FakeDeviceSpec fast = unit("usb-b", 2, 2);
    fast.drift_ppb = 80000;   // +80 ppm
    FakeDeviceSpec slow = unit("usb-c", 2, 2);
    slow.drift_ppb = -150000;
    FakeDeviceSet set({unit("usb-a", 2, 2), fast, slow}, kPeriod);
    Master m;
    Follower fb, fc;
    std::string error;
    CHECK(set.buffer_frames() == 0);
    CHECK(set.state(0) == DeviceState::Closed);
    CHECK(set.open(config("usb-a", {"usb-b", "usb-c"}), m, {&fb, &fc}, error));
    CHECK(set.activate(error));
    CHECK(set.device_count() == 3 && set.sample_rate() == kRate && set.buffer_frames() == kPeriod);
    // Ten minutes at 48 kHz.
    const uint64_t steps = 600ull * kRate / kPeriod;
    for (uint64_t i = 0; i < steps; ++i) CHECK(set.step());
    const uint64_t n = steps * kPeriod;
    CHECK(set.frames(0) == n);
    CHECK(set.frames(1) == n * 1000080 / 1000000);
    CHECK(set.frames(2) == n * 999850 / 1000000);
    CHECK(set.frames(1) - n == 2304 && n - set.frames(2) == 4320);
    // Every completed period delivered, back to back, none early.
    for (uint32_t d = 1; d < 3; ++d) {
        CHECK(set.delivered(d) <= set.frames(d) && set.frames(d) - set.delivered(d) < kPeriod);
    }
    CHECK(fb.contiguous && fc.contiguous && fb.periods * kPeriod == set.delivered(1));
    CHECK(m.periods == steps && set.xruns(0) == 0 && set.xruns(1) == 0);
    CHECK(set.state(9) == DeviceState::Closed && set.frames(9) == 0);
    set.deactivate();
    CHECK(set.state(1) == DeviceState::Closed && !set.step());
    return 0;
}

int test_jitter_moves_callbacks_not_clock() {
    FakeDeviceSpec late = unit("usb-b");
    late.jitter = {200, 0, 0};
    FakeDeviceSet set({unit("usb-a"), late}, kPeriod);
    Master m;
    Follower f;
    std::string error;
    CHECK(set.open(config("usb-a", {"usb-b"}), m, {&f}, error) && set.activate(error));
    uint64_t most_in_one_step = 0;
    for (int i = 0; i < 300; ++i) {
        const uint64_t before = f.periods;
        CHECK(set.step());
        if (f.periods - before > most_in_one_step) most_in_one_step = f.periods - before;
        CHECK(set.frames(1) == set.frames(0));
    }
    CHECK(most_in_one_step == 3);   // a late callback, then the two behind it
    CHECK(f.contiguous && set.delivered(1) <= set.frames(1));
    CHECK(set.frames(1) - set.delivered(1) < 2 * kPeriod);
    return 0;
}

int test_latency_lands_exactly() {
    FakeDeviceSpec a = unit("usb-a", 2, 2);
    a.in_latency = 37;
    a.out_latency = 41;
    a.clicks = {300, 9000};
    FakeDeviceSet set({a}, kPeriod);
    Master m;
    m.play_at = 1000;
    std::string error;
    CHECK(set.open(config("usb-a", {}), m, {}, error) && set.activate(error));
    for (int i = 0; i < 20; ++i) CHECK(set.step());
    CHECK(m.click_seen == 337 && m.click_on_every_channel);
    CHECK(set.first_heard(0) == 1041);
    CHECK(set.first_heard(1) == UINT64_MAX);
    return 0;
}

int test_unplug_follower_then_master() {
    FakeDeviceSpec b = unit("usb-b");
    b.unplug_at = 10 * kPeriod + 5;
    FakeDeviceSpec a = unit("usb-a");
    a.unplug_at = 40 * kPeriod;
    FakeDeviceSet set({a, b}, kPeriod);
    Master m;
    Follower f;
    std::string error;
    CHECK(set.open(config("usb-a", {"usb-b"}), m, {&f}, error) && set.activate(error));
    for (int i = 0; i < 20; ++i) CHECK(set.step());
    CHECK(set.state(1) == DeviceState::Gone && set.state(0) == DeviceState::Running);
    CHECK(f.periods == 10 && set.delivered(1) == 10 * kPeriod);
    CHECK(set.frames(1) == 10 * kPeriod + 5);
    CHECK(!set.fatal() && set.fatal_reason().empty());
    for (int i = 20; i < 40; ++i) CHECK(set.step());
    CHECK(!set.step());
    CHECK(set.fatal() && set.state(0) == DeviceState::Gone);
    CHECK(set.fatal_reason().find("master") != std::string::npos);
    CHECK(m.periods == 40 && set.frames(0) == 40 * kPeriod);
    set.deactivate();
    CHECK(set.state(1) == DeviceState::Gone);
    return 0;
}

int test_xrun_drops_one_period() {
    FakeDeviceSet set({unit("usb-a"), unit("usb-b")}, kPeriod);
    Master m;
    Follower f;
    std::string error;
    CHECK(set.open(config("usb-a", {"usb-b"}), m, {&f}, error) && set.activate(error));
    CHECK(set.step());
    set.inject_xrun(1);
    CHECK(set.step() && set.step());
    CHECK(set.xruns(1) == 1 && set.xruns(0) == 0);
    CHECK(f.periods == 2 && set.delivered(1) == 3 * kPeriod && !f.contiguous);
    return 0;
}

int test_step_allocates_nothing() {
    FakeDeviceSpec b = unit("usb-b");
    b.drift_ppb = 1000000;
    b.jitter = {64, 0};
    b.clicks = {10, 2000, 4000};
    b.unplug_at = 300 * kPeriod;
    FakeDeviceSpec a = unit("usb-a");
    a.clicks = {500};
    FakeDeviceSet set({a, b, unit("usb-c")}, kPeriod);
    Master m;
    m.play_at = 700;
    Follower fb, fc;
    std::string error;
    CHECK(set.open(config("usb-a", {"usb-b", "usb-c"}), m, {&fb, &fc}, error));
    CHECK(set.activate(error));
    const long before = g_allocations.load();
    for (int i = 0; i < 1000; ++i) CHECK(set.step());
    CHECK(g_allocations.load() == before);
    CHECK(set.state(1) == DeviceState::Gone && fc.periods == 1000);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_enumerate_numbers_by_key();
    failed += test_open_refusals();
    failed += test_drift_exact_to_the_frame();
    failed += test_jitter_moves_callbacks_not_clock();
    failed += test_latency_lands_exactly();
    failed += test_unplug_follower_then_master();
    failed += test_xrun_drops_one_period();
    failed += test_step_allocates_nothing();
    if (failed == 0) std::printf("fake_device_set: all passed\n");
    return failed == 0 ? 0 : 1;
}
