// SPDX-License-Identifier: GPL-3.0-or-later
//
// The status block's channel (ADR-0356 section 15): a Classic default with
// no paths, the latest snapshot wins, a read is never torn while the audio
// side publishes, and a read without a publish says so.
#include <cstdio>
#include <cstring>
#include <thread>

#include "sonora/finisher/modern/status.h"

using namespace sonora::finisher::modern;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

void fill(StatusSnapshot& s, std::uint32_t n) {
    s.engine = StatusEngine::Modern;
    s.learn = LearnState::Idle;
    s.path_count = 1 + n % kMaxPaths;
    s.total_latency_samples = n;
    set_status_id(s.role, "bass");
    for (std::size_t p = 0; p < kMaxPaths; ++p) {
        s.paths[p].latency_samples = n;
        s.paths[p].peak_db = static_cast<float>(n % 1000);
        s.paths[p].rms_db = static_cast<float>(n % 1000);
        s.paths[p].eco = (n & 1u) != 0;
        s.paths[p].gated_off = (n & 1u) != 0;
    }
}

bool consistent(const StatusSnapshot& s) {
    const std::uint32_t n = s.total_latency_samples;
    if (s.path_count != 1 + n % kMaxPaths) return false;
    for (const PathStatus& p : s.paths) {
        if (p.latency_samples != n || p.peak_db != static_cast<float>(n % 1000) ||
            p.eco != ((n & 1u) != 0) || p.gated_off != p.eco) {
            return false;
        }
    }
    return true;
}

void classic_default() {
    StatusChannel ch;
    StatusSnapshot s;
    s.path_count = 9;
    CHECK(!ch.read(s));
    CHECK(s.engine == StatusEngine::Classic);
    CHECK(s.path_count == 0);
    CHECK(s.total_latency_samples == 0);
    CHECK(s.role[0] == '\0');
    CHECK(s.learn == LearnState::Idle);
}

void latest_wins() {
    StatusChannel ch;
    fill(ch.back(), 3);
    ch.publish();
    fill(ch.back(), 4);
    set_status_id(ch.back().paths[0].id, "sub_bass_path_with_a_name_longer_than_the_field");
    ch.publish();
    StatusSnapshot s;
    CHECK(ch.read(s));
    CHECK(s.total_latency_samples == 4);
    CHECK(s.serial == 2);
    CHECK(std::strlen(s.paths[0].id.data()) == kStatusIdChars - 1);
    CHECK(std::strcmp(s.role.data(), "bass") == 0);
    StatusSnapshot again;
    CHECK(!ch.read(again));   // nothing new: same snapshot, not fresh
    CHECK(again.serial == 2);
}

// Bounded by the count of publishes, not by time.
void never_torn() {
    constexpr std::uint32_t kPublishes = 200000;
    StatusChannel ch;
    std::atomic<bool> done{false};
    std::thread audio([&] {
        for (std::uint32_t n = 1; n <= kPublishes; ++n) {
            fill(ch.back(), n);
            ch.publish();
        }
        done.store(true, std::memory_order_release);
    });
    std::uint64_t last = 0;
    std::uint32_t torn = 0, backwards = 0;
    StatusSnapshot s;
    for (;;) {
        const bool finished = done.load(std::memory_order_acquire);
        if (ch.read(s)) {
            if (!consistent(s)) ++torn;
            if (s.serial <= last) ++backwards;
            last = s.serial;
        }
        if (finished) break;
    }
    audio.join();
    ch.read(s);
    CHECK(torn == 0);
    CHECK(backwards == 0);
    CHECK(s.serial == kPublishes);
    CHECK(s.total_latency_samples == kPublishes);
}

}  // namespace

int main() {
    classic_default();
    latest_wins();
    never_torn();
    if (failures != 0) return 1;
    std::printf("native_finisher_status: ok\n");
    return 0;
}
