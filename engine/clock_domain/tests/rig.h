// SPDX-License-Identifier: GPL-3.0-or-later
//
// The clock domain on a FakeDeviceSet: a master and one follower, stepped
// by the test one master period at a time; no thread, no clock. The
// follower's capture is replaced by a signal of its own frame clock, so a
// test knows exactly what each follower frame held.
#pragma once

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "sonora/clock_domain/clock_domain.h"
#include "sonora/fake_device_set.h"

namespace cd = sonora::clock_domain;

namespace rig {

inline std::atomic<uint64_t> allocations{0};
inline int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++rig::failures;                                                     \
        }                                                                        \
    } while (0)

using sonora::backend::AudioBlock;
using sonora::backend::DeviceStream;

constexpr uint32_t kRate = 48000;

// Follower frame n -> the sample its converter produced.
using Signal = float (*)(uint64_t n);

inline float sine_1k(uint64_t n) {
    return static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 1000.0 *
                                       static_cast<double>(n % kRate) / kRate));
}

// Bits that change every frame and never repeat in a test's span.
inline float pattern(uint64_t n) {
    uint32_t x = static_cast<uint32_t>(n * 2654435761u) ^ 0x9e3779b9u;
    x ^= x >> 15;
    return static_cast<float>(x & 0xffffff) / 16777216.0f - 0.5f;
}

class SignalStream final : public DeviceStream {
public:
    SignalStream(DeviceStream& inner, Signal signal, uint32_t period)
        : inner_(inner), signal_(signal), buf_(period), ptr_{buf_.data()} {}
    void transfer(const AudioBlock& block) noexcept SONORA_RT override {
        for (uint32_t f = 0; f < block.nframes; ++f) buf_[f] = signal_(block.frame_time + f);
        AudioBlock b = block;
        b.inputs = ptr_;
        b.input_count = 1;
        inner_.transfer(b);
    }

private:
    DeviceStream& inner_;
    Signal signal_;
    std::vector<float> buf_;
    const float* ptr_[1];
};

class Master final : public sonora::backend::ProcessCallback {
public:
    Master(cd::ClockDomain& domain, std::size_t frames) : out(frames, 0.0f), domain_(domain) {}
    void process(const AudioBlock& block) noexcept SONORA_RT override {
        domain_.process(block.frame_time, block.nframes);
        const float* in = domain_.input(0, 0);
        for (uint32_t f = 0; f < block.nframes && kept_ < out.size(); ++f) out[kept_++] = in[f];
    }
    std::vector<float> out;

private:
    cd::ClockDomain& domain_;
    std::size_t kept_ = 0;
};

struct Options {
    int64_t drift_ppb = 0;
    uint32_t period = 256;
    std::vector<uint32_t> jitter;
    Signal signal = sine_1k;
    bool shared_clock = false;
    std::size_t capture_frames = 0;
    uint64_t unplug_at = UINT64_MAX;
};

inline sonora::backend::FakeDeviceSpec spec(const char* key, int64_t drift,
                                            std::vector<uint32_t> jitter,
                                            uint64_t unplug_at = UINT64_MAX) {
    sonora::backend::FakeDeviceSpec s;
    s.info.id.unit_key = key;
    s.info.in_channels = 1;
    s.info.out_channels = 1;
    s.info.sample_rate = kRate;
    s.drift_ppb = drift;
    s.jitter = std::move(jitter);
    s.unplug_at = unplug_at;
    return s;
}

// Built on the heap so the references between the parts stay put.
struct Rig {
    explicit Rig(const Options& o)
        : set({spec("unit-a", 0, {}), spec("unit-b", o.drift_ppb, o.jitter, o.unplug_at)}, o.period),
          domain(set, config(o)),
          signal(domain.follower(0).stream(), o.signal, o.period),
          master(domain, o.capture_frames) {
        domain.set_shared_clock(0, o.shared_clock);
        sonora::backend::DeviceSetConfig dc;
        dc.client_name = "clock-domain-test";
        dc.required_rate = kRate;
        dc.master.unit_key = "unit-a";
        dc.followers.push_back({"unit-b"});
        std::string why;
        set.enumerate();
        const bool opened = set.open(dc, master, {&signal}, why) && set.activate(why);
        if (!opened) std::fprintf(stderr, "rig: %s\n", why.c_str());
        CHECK(opened);
    }
    static cd::ClockDomainConfig config(const Options& o) {
        cd::ClockDomainConfig c;
        c.follower_channels = {1};
        c.max_period = o.period;
        return c;
    }
    cd::FollowerInput& follower() { return domain.follower(0); }
    // Steps until the follower locks or `limit` periods pass; the periods.
    uint32_t step_until_locked(uint32_t limit) {
        for (uint32_t k = 1; k <= limit; ++k) {
            set.step();
            if (follower().lock_state() == cd::LockState::Locked) return k;
        }
        return limit + 1;
    }

    sonora::backend::FakeDeviceSet set;
    cd::ClockDomain domain;
    SignalStream signal;
    Master master;
};

// Phase of a 1 kHz sine heard at the master's clock, over out[from, from+len),
// as a delay in master frames. The follower's 1 kHz runs at 1000 (1 + d) Hz
// against the master's frames.
inline double delay_frames(const std::vector<float>& out, std::size_t from, std::size_t len,
                           double drift) {
    const double w = 2.0 * 3.14159265358979323846 * 1000.0 * (1.0 + drift) / kRate;
    double i = 0.0, q = 0.0;
    for (std::size_t m = from; m < from + len; ++m) {
        i += out[m] * std::sin(w * static_cast<double>(m));
        q += out[m] * std::cos(w * static_cast<double>(m));
    }
    // out = sin(w (m - D)) -> i ~ cos(wD), q ~ -sin(wD).
    return std::atan2(-q, i) / w;
}

// Wrapped difference of two delays, in frames, modulo one cycle.
inline double delay_diff(double a, double b, double drift) {
    const double cycle = kRate / (1000.0 * (1.0 + drift));
    double d = std::fmod(a - b, cycle);
    if (d > cycle / 2) d -= cycle;
    if (d < -cycle / 2) d += cycle;
    return d;
}

inline double amplitude(const std::vector<float>& out, std::size_t from, std::size_t len) {
    double s = 0.0;
    for (std::size_t m = from; m < from + len; ++m) s += static_cast<double>(out[m]) * out[m];
    return std::sqrt(2.0 * s / static_cast<double>(len));
}

// Largest second difference: a sine of w never exceeds w^2; a click does.
inline double roughness(const std::vector<float>& out, std::size_t from, std::size_t to) {
    double worst = 0.0;
    for (std::size_t m = from + 2; m < to; ++m) {
        worst = std::max(worst, std::fabs(static_cast<double>(out[m]) - 2.0 * out[m - 1] + out[m - 2]));
    }
    return worst;
}

inline int finish(const char* name) {
    if (failures == 0) std::printf("%s: ok\n", name);
    return failures == 0 ? 0 : 1;
}

}  // namespace rig

// Counted so a test can assert the audio thread never allocated.
void* operator new(std::size_t n) {
    rig::allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
