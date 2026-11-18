// SPDX-License-Identifier: GPL-3.0-or-later
//
// One alignment target across interfaces (ADR-0289 §3, plan
// drivers.multi_interface S3): align_devices()'s arithmetic, the DevicePad
// that applies it, and two interfaces of a FakeDeviceSet stepped by periods
// (no thread, no clock) with different input, output and domain latencies:
// a click entering both at once reaches the session on the same frame, a
// frame played on both is heard at the same moment, and a click played in
// time with what was heard is placed by the shared record latency at the
// timeline frame it was played against, on either interface.
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/device_alignment.h"
#include "sonora/device_pad.h"
#include "sonora/fake_device_set.h"

namespace {

int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

using sonora::DeviceAlignment;
using sonora::DeviceLatency;
using sonora::DevicePad;
using sonora::backend::AudioBlock;

static_assert(sonora::kMaxAlignedDevices == sonora::backend::kMaxDevices,
              "the pad's device limit is the contract's");

constexpr uint32_t kPeriod = 64;
constexpr uint32_t kRate = 48000;

DeviceLatency device(uint32_t in, uint32_t out, uint32_t domain, uint32_t first_in, uint32_t first_out) {
    DeviceLatency d;
    d.input_frames = in;
    d.output_frames = out;
    d.domain_frames = domain;
    d.first_input = first_in;
    d.inputs = 1;
    d.first_output = first_out;
    d.outputs = 1;
    return d;
}

void test_arithmetic() {
    const DeviceLatency devs[3] = {device(40, 30, 0, 0, 0), device(90, 70, 64, 1, 1), device(10, 10, 32, 2, 2)};
    const DeviceAlignment a = sonora::align_devices(devs, 3, 720, 4096);
    CHECK(a.device_count == 3);
    CHECK(a.input_path == 154 && a.output_path == 134);
    CHECK(a.input_pad[0] == 114 && a.input_pad[1] == 0 && a.input_pad[2] == 112);
    CHECK(a.output_pad[0] == 104 && a.output_pad[1] == 0 && a.output_pad[2] == 92);
    CHECK(a.record_latency == 288);
    // The one target: slowest input + plug-ins + slowest output.
    CHECK(a.target_frames == 288 + 720);
    CHECK(a.shortfall_frames == 0);

    // A pad over the maximum is clamped and reported, never refused.
    const DeviceAlignment c = sonora::align_devices(devs, 3, 0, 100);
    CHECK(c.input_pad[0] == 100 && c.shortfall_frames == 14);

    // One device: nothing to pad; the record latency is its round trip.
    const DeviceAlignment one = sonora::align_devices(devs, 1, 0, 4096);
    CHECK(one.input_pad[0] == 0 && one.output_pad[0] == 0 && one.record_latency == 70);
}

// A pad change lands at a block boundary, fades over kFadeFrames and then
// reads exactly the new delay; history kept, so no silence gap.
void test_runtime_change_crossfades_to_the_new_delay() {
    DevicePad pad(2, 0, 512, kPeriod);
    const DeviceLatency devs[2] = {device(0, 0, 0, 0, 0), device(100, 0, 0, 1, 1)};
    DeviceAlignment a = sonora::align_devices(devs, 2, 0, 512);
    CHECK(a.input_pad[0] == 100);
    std::vector<float> x0(kPeriod), x1(kPeriod);
    const float* in[2] = {x0.data(), x1.data()};
    auto ramp = [](int64_t t) { return static_cast<float>(t % 1000) + 1.0f; };
    int64_t t = 0;
    bool exact = true;
    for (int blk = 0; blk < 40; ++blk) {
        if (blk == 20) {
            // The device's input latency is re-measured: 100 -> 37 frames late.
            const DeviceLatency now[2] = {device(0, 0, 0, 0, 0), device(37, 0, 0, 1, 1)};
            a = sonora::align_devices(now, 2, 0, 512);
            CHECK(a.input_pad[0] == 37);
        }
        for (uint32_t i = 0; i < kPeriod; ++i) x0[i] = x1[i] = ramp(t + i);
        AudioBlock raw{};
        raw.inputs = in;
        raw.input_count = 2;
        raw.nframes = kPeriod;
        const AudioBlock b = pad.inputs(raw, a);
        const uint32_t d = a.input_pad[0];
        for (uint32_t i = 0; i < kPeriod; ++i) {
            const int64_t at = t + i;
            if (at < 100 + kPeriod) continue;   // the line's first fill
            const bool fading = blk == 20 && i < DevicePad::kFadeFrames;
            const float want = ramp(at - d);
            if (!fading && b.inputs[0][i] != want) exact = false;
            if (fading) {
                const float lo = std::min(ramp(at - 100), ramp(at - 37));
                const float hi = std::max(ramp(at - 100), ramp(at - 37));
                if (b.inputs[0][i] < lo || b.inputs[0][i] > hi) exact = false;
            }
        }
        t += kPeriod;
    }
    CHECK(exact);
}

// The master's callback and a follower's stream, glued the way the session
// binding (S4) will: the follower's capture reaches the master one period
// late and its playback leaves one period late (its domain latency), and
// the pad aligns both against the master.
class Glue final : public sonora::backend::ProcessCallback, public sonora::backend::DeviceStream {
public:
    Glue(const DeviceAlignment& a, uint64_t play_at) : align_(a), play_at_(play_at) {}

    void process(const AudioBlock& b) noexcept SONORA_RT override {
        const float* in[2] = {b.inputs[0], follower_in_};
        float* out[2] = {out0_, follower_next_};
        AudioBlock blk = b;
        blk.inputs = in;
        blk.input_count = 2;
        blk.outputs = out;
        blk.output_count = 2;
        const AudioBlock padded = pad_.inputs(blk, align_);
        for (uint32_t c = 0; c < 2; ++c) {
            for (uint32_t i = 0; i < b.nframes; ++i) {
                if (arrival[c] == UINT64_MAX && padded.inputs[c][i] != 0.0f) arrival[c] = frame_ + i;
            }
        }
        for (uint32_t i = 0; i < b.nframes; ++i) out0_[i] = follower_next_[i] = frame_ + i == play_at_ ? 1.0f : 0.0f;
        pad_.outputs(padded, align_);
        for (uint32_t i = 0; i < b.nframes; ++i) b.outputs[0][i] = out0_[i];
        frame_ += b.nframes;
    }

    void transfer(const AudioBlock& b) noexcept SONORA_RT override {
        for (uint32_t i = 0; i < b.nframes; ++i) {
            follower_in_[i] = b.inputs[0][i];
            b.outputs[0][i] = follower_play_[i];
            follower_play_[i] = follower_next_[i];
        }
    }

    uint64_t arrival[2] = {UINT64_MAX, UINT64_MAX};

private:
    DevicePad pad_{2, 2, 1024, kPeriod};
    DeviceAlignment align_;
    uint64_t play_at_;
    uint64_t frame_ = 0;
    float out0_[kPeriod] = {};
    float follower_in_[kPeriod] = {};
    float follower_next_[kPeriod] = {};
    float follower_play_[kPeriod] = {};
};

sonora::backend::FakeDeviceSpec spec(const std::string& key, uint32_t in, uint32_t out, uint64_t click) {
    sonora::backend::FakeDeviceSpec s;
    s.info.id.unit_key = key;
    s.info.in_channels = 1;
    s.info.out_channels = 1;
    s.info.sample_rate = kRate;
    s.in_latency = in;
    s.out_latency = out;
    s.clicks = {click};
    return s;
}

// Interface 1 (master): in 40, out 30. Interface 2 (follower): in 90, out 70,
// and one period each way through its domain. A frame the session plays at
// T is heard on both at T + 134; the musician's click, played in time with
// it, enters both converters then and reaches the session on both at
// T + 134 + 154, which the shared record latency 288 places back at T.
void test_two_interfaces_land_on_the_same_sample() {
    constexpr uint64_t kT = 1000;
    const DeviceLatency devs[2] = {device(40, 30, 0, 0, 0), device(90, 70, kPeriod, 1, 1)};
    const DeviceAlignment a = sonora::align_devices(devs, 2, 0, 1024);
    CHECK(a.record_latency == 288);
    const uint64_t heard = kT + a.output_path;
    sonora::backend::FakeDeviceSet set({spec("usb-a", 40, 30, heard), spec("usb-b", 90, 70, heard)}, kPeriod);
    Glue glue(a, kT);
    sonora::backend::DeviceSetConfig cfg;
    cfg.required_rate = kRate;
    cfg.master.unit_key = "usb-a";
    sonora::backend::DeviceId b;
    b.unit_key = "usb-b";
    cfg.followers = {b};
    std::string error;
    CHECK(set.open(cfg, glue, {&glue}, error) && set.activate(error));
    for (int k = 0; k < 40; ++k) set.step();
    CHECK(set.first_heard(0) == heard);
    CHECK(set.first_heard(1) == heard);
    CHECK(glue.arrival[0] == heard + a.input_path);
    CHECK(glue.arrival[1] == heard + a.input_path);
    CHECK(glue.arrival[0] - a.record_latency == kT);
    CHECK(glue.arrival[1] - a.record_latency == kT);
    set.deactivate();
    std::printf("device_alignment: heard %llu/%llu, arrived %llu/%llu, placed at %llu\n",
                static_cast<unsigned long long>(set.first_heard(0)),
                static_cast<unsigned long long>(set.first_heard(1)),
                static_cast<unsigned long long>(glue.arrival[0]),
                static_cast<unsigned long long>(glue.arrival[1]),
                static_cast<unsigned long long>(glue.arrival[1] - a.record_latency));
}

}  // namespace

int main() {
    test_arithmetic();
    test_runtime_change_crossfades_to_the_new_delay();
    test_two_interfaces_land_on_the_same_sample();
    if (failures != 0) return 1;
    std::printf("device_alignment: ok\n");
    return 0;
}
