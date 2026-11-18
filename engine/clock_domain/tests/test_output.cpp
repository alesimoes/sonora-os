// SPDX-License-Identifier: GPL-3.0-or-later
// The playback half of a follower (FollowerOutput; plan
// drivers.multi_interface S5): what the session writes for a follower's
// outputs reaches that device. On a shared clock (ADR-0125) it is the same
// bits, delayed by exactly latency_frames(); on a drifting follower it holds
// a steady delay with no short ring once settled; a full ring or an
// oversize period is counted and never waited on.
#include <cmath>

#include "rig.h"

namespace {

constexpr uint32_t kPeriod = 256;

// Records what the follower device was given to play, by device frame.
class PlayedStream final : public rig::DeviceStream {
public:
    PlayedStream(rig::DeviceStream& inner, std::size_t frames) : played(frames, 0.0f), inner_(inner) {}
    void transfer(const rig::AudioBlock& block) noexcept SONORA_RT override {
        inner_.transfer(block);
        if (block.output_count == 0 || block.outputs[0] == nullptr) return;
        for (uint32_t f = 0; f < block.nframes; ++f) {
            const uint64_t at = block.frame_time + f;
            if (at < played.size()) played[at] = block.outputs[0][f];
        }
    }
    std::vector<float> played;

private:
    rig::DeviceStream& inner_;
};

// Runs the domain and writes `signal` of the master's frame to follower 0.
class Writer final : public sonora::backend::ProcessCallback {
public:
    Writer(cd::ClockDomain& domain, rig::Signal signal) : domain_(domain), signal_(signal), buf_(kPeriod) {}
    void process(const rig::AudioBlock& block) noexcept SONORA_RT override {
        domain_.process(block.frame_time, block.nframes);
        for (uint32_t f = 0; f < block.nframes; ++f) buf_[f] = signal_(block.frame_time + f);
        const float* planes[1] = {buf_.data()};
        domain_.push_output(0, planes, 1, block.nframes);
    }

private:
    cd::ClockDomain& domain_;
    rig::Signal signal_;
    std::vector<float> buf_;
};

struct OutRig {
    OutRig(int64_t drift_ppb, rig::Signal signal, std::size_t frames, bool shared)
        : set({rig::spec("unit-a", 0, {}), rig::spec("unit-b", drift_ppb, {})}, kPeriod),
          domain(set, config()),
          played(domain.follower(0).stream(), frames),
          writer(domain, signal) {
        domain.set_shared_clock(0, shared);
        sonora::backend::DeviceSetConfig dc;
        dc.client_name = "follower-output-test";
        dc.required_rate = rig::kRate;
        dc.master.unit_key = "unit-a";
        dc.followers.push_back({"unit-b"});
        std::string why;
        set.enumerate();
        const bool opened = set.open(dc, writer, {&played}, why) && set.activate(why);
        if (!opened) std::fprintf(stderr, "out rig: %s\n", why.c_str());
        CHECK(opened);
    }
    static cd::ClockDomainConfig config() {
        cd::ClockDomainConfig c;
        c.follower_channels = {1};
        c.follower_out_channels = {1};
        c.max_period = kPeriod;
        return c;
    }
    const cd::FollowerOutput& out() const { return *domain.output(0); }

    sonora::backend::FakeDeviceSet set;
    cd::ClockDomain domain;
    PlayedStream played;
    Writer writer;
};

void shared_clock_is_a_copy() {
    constexpr std::size_t kFrames = 2000 * kPeriod;
    auto r = std::make_unique<OutRig>(0, rig::pattern, kFrames, true);
    for (int k = 0; k < 2000; ++k) r->set.step();
    CHECK(r->out().ratio() == 1.0);
    const uint32_t latency = r->out().latency_frames();
    // The input's latency: one figure covers both directions.
    CHECK(latency == r->domain.follower(0).latency_frames());
    std::size_t wrong = 0;
    const std::size_t heard = std::min<std::size_t>(kFrames, static_cast<std::size_t>(r->set.delivered(1)));
    for (std::size_t d = 0; d < heard; ++d) {
        const float want = d < latency ? 0.0f : rig::pattern(d - latency);
        if (r->played.played[d] != want) ++wrong;
    }
    std::printf("shared clock: %zu frames played, %zu wrong, latency %u\n", heard, wrong, latency);
    CHECK(heard > kFrames / 2);
    CHECK(wrong == 0);
    CHECK(r->out().overruns() == 0);
    CHECK(r->out().underruns() == 0);
    CHECK(r->out().recentres() == 0);
}

// A 1 kHz sine at the master's clock heard on a follower 80 ppm fast: once
// settled, its delay at the follower stays put to well under a frame.
void drift_holds_a_steady_delay() {
    constexpr int64_t kPpb = 80 * 1000;
    constexpr uint32_t kPeriods = 12000;
    constexpr std::size_t kFrames = static_cast<std::size_t>(kPeriods) * kPeriod + 4 * kPeriod;
    auto r = std::make_unique<OutRig>(kPpb, rig::sine_1k, kFrames, false);
    for (uint32_t k = 0; k < kPeriods; ++k) r->set.step();
    const double drift = 1.0 / (1.0 + 80e-6) - 1.0;   // master frames per follower frame
    const std::vector<float>& p = r->played.played;
    const std::size_t len = 48000;
    const std::size_t a = kFrames / 2;
    const std::size_t b = static_cast<std::size_t>(r->set.delivered(1)) - len - kPeriod;
    const double da = rig::delay_frames(p, a, len, drift);
    const double db = rig::delay_frames(p, b, len, drift);
    const double moved = rig::delay_diff(da, db, drift);
    std::printf("+80 ppm: output ratio %.9f, delay moved %.4f frames over %zu frames\n",
                r->out().ratio(), moved, b - a);
    CHECK(std::fabs(moved) < 0.5);
    CHECK(rig::amplitude(p, b, len) > 0.9);
    CHECK(std::fabs(r->out().ratio() - 1.0 / (1.0 + 80e-6)) < 20e-6);
    CHECK(r->out().overruns() == 0);
    CHECK(r->out().recentres() == 0);
}

void full_ring_and_oversize_are_counted() {
    cd::FollowerConfig fc;
    fc.channels = 2;
    fc.max_period = kPeriod;
    cd::FollowerInput input(fc);
    cd::FollowerOutput out({2, kPeriod, 4}, input);
    std::vector<float> plane(kPeriod, 0.25f);
    const float* planes[2] = {plane.data(), nullptr};
    // Nobody renders: the ring fills and every push past it is an overrun.
    for (int k = 0; k < 20; ++k) out.push(planes, 2, kPeriod);
    CHECK(out.overruns() > 0);
    // An oversize period: silence out, counted, the ring untouched.
    std::vector<float> l(2 * kPeriod, 1.0f), rch(2 * kPeriod, 1.0f);
    float* outs[2] = {l.data(), rch.data()};
    const rig::AudioBlock big{nullptr, 0, outs, 2, 2 * kPeriod, 0, 0};
    out.render(big);
    CHECK(out.oversize_periods() == 1);
    CHECK(l[0] == 0.0f && rch[2 * kPeriod - 1] == 0.0f);
    // A normal period still plays: the prefill's silence first.
    const rig::AudioBlock one{nullptr, 0, outs, 2, kPeriod, 0, 0};
    out.render(one);
    CHECK(l[0] == 0.0f);
    CHECK(out.underruns() == 0);
}

}  // namespace

int main() {
    shared_clock_is_a_copy();
    drift_holds_a_steady_delay();
    full_ring_and_oversize_are_counted();
    return rig::finish("clock_domain_output");
}
