// SPDX-License-Identifier: GPL-3.0-or-later
// A real follower thread calls transfer() while the master's thread pulls
// (ADR-0289 §2, §7): on a shared clock the stream comes out bit for bit,
// with no underrun, overrun or marker. Each side waits on the other's
// progress counter, never on time; a side that stops moving fails the test
// instead of hanging it. Run it under TSan as well.
#include <thread>

#include "rig.h"

namespace {

constexpr uint32_t kPeriod = 64;
constexpr uint32_t kPeriods = 20000;
// Spins with no progress from the other side before the test gives up.
constexpr uint64_t kStuck = uint64_t{1} << 28;

std::atomic<uint32_t> produced{0};
std::atomic<uint32_t> pulled{0};
std::atomic<bool> stuck{false};

// Waits until `ready()` or the other side stops moving.
template <typename Ready>
bool wait_for(const std::atomic<uint32_t>& other, Ready ready) {
    uint32_t seen = other.load(std::memory_order_acquire);
    uint64_t idle = 0;
    while (!ready()) {
        if (stuck.load(std::memory_order_acquire)) return false;
        const uint32_t now = other.load(std::memory_order_acquire);
        idle = now == seen ? idle + 1 : 0;
        seen = now;
        if (idle > kStuck) {
            stuck.store(true, std::memory_order_release);
            return false;
        }
        std::this_thread::yield();
    }
    return true;
}

void producer(cd::FollowerInput& f) {
    std::vector<float> buf(kPeriod);
    const float* ptr[1] = {buf.data()};
    sonora::backend::AudioBlock b{};
    b.inputs = ptr;
    b.input_count = 1;
    b.nframes = kPeriod;
    for (uint32_t k = 0; k < kPeriods; ++k) {
        // Period k is delivered once the master has run period k, as the
        // FakeDeviceSet orders them; the master may already be in k + 1.
        if (!wait_for(pulled, [&] { return k < pulled.load(std::memory_order_acquire); })) return;
        for (uint32_t i = 0; i < kPeriod; ++i) buf[i] = rig::pattern(uint64_t{k} * kPeriod + i);
        b.frame_time = uint64_t{k} * kPeriod;
        f.stream().transfer(b);
        produced.store(k + 1, std::memory_order_release);
    }
}

}  // namespace

int main() {
    cd::FollowerConfig c;
    c.channels = 1;
    c.max_period = kPeriod;
    auto f = std::make_unique<cd::FollowerInput>(c);
    f->set_shared_clock(true);
    std::vector<float> out(static_cast<std::size_t>(kPeriods) * kPeriod);
    std::thread follower(producer, std::ref(*f));
    for (uint32_t j = 0; j < kPeriods; ++j) {
        // At most one period ahead of the follower: the prefill's spare
        // period covers it, so the ring never runs dry.
        if (!wait_for(produced, [&] { return produced.load(std::memory_order_acquire) + 1 >= j; })) break;
        // One clock: the follower's count is the master's.
        f->pull(uint64_t{j} * kPeriod, uint64_t{j} * kPeriod, kPeriod);
        std::copy(f->channel(0), f->channel(0) + kPeriod, out.begin() + uint64_t{j} * kPeriod);
        pulled.store(j + 1, std::memory_order_release);
    }
    follower.join();
    CHECK(!stuck.load());
    CHECK(f->underruns() == 0);
    CHECK(f->overruns() == 0);
    cd::Discontinuity d{};
    CHECK(!f->pop_marker(d));
    const uint64_t latency = f->latency_frames();
    std::size_t wrong = 0;
    for (std::size_t m = 0; m < out.size(); ++m) {
        const float want = m < latency ? 0.0f : rig::pattern(m - latency);
        if (out[m] != want) ++wrong;
    }
    std::printf("threads: %u periods, latency %llu, %zu wrong samples\n", kPeriods,
                static_cast<unsigned long long>(latency), wrong);
    CHECK(wrong == 0);
    return rig::finish("clock_domain_threads");
}
