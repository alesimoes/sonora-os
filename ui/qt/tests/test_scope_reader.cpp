// SPDX-License-Identifier: GPL-3.0-or-later
//
// The scope reader (ADR-0354 section 2) on a scripted ring:
//   - new pairs are counted from the write count, never from the copy;
//   - pairs overwritten before the read are counted as lost, not drawn;
//   - a source switch (generation, or a count that went backwards) shows
//     nothing of the old source and counts from the new baseline;
//   - a ring that stops advancing, a dead engine or a failed read is stale,
//     counted in ticks and never in time.
#include <cmath>
#include <cstdio>

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

[[maybe_unused]] static bool approx(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

#include <algorithm>

#include "loudness/scope_reader.h"

using namespace sonora::ui;

namespace {

struct Ring {
    ScopeCopy copy;
    bool ok = true;

    // The ring after `total` pairs have ever been written: the latest 2048.
    void write_to(uint64_t total) {
        copy.write_count = total;
        const std::size_t n = static_cast<std::size_t>(std::min<uint64_t>(total, kScopeMaxPairs));
        copy.pairs.assign(n, ScopePair{0.5f, 0.5f});
    }
};

}  // namespace

int main() {
    Ring ring;
    ScopeReader reader([&ring](ScopeCopy& out) {
        if (!ring.ok) return false;
        out = ring.copy;
        return true;
    });

    // Before anything is read the scope is stale: nothing was ever drawn.
    CHECK(reader.stale());

    ring.write_to(100);
    reader.poll(true);
    CHECK(reader.fresh() == 100);
    CHECK(!reader.stale());
    CHECK(!reader.generationChanged());

    ring.write_to(150);
    reader.poll(true);
    CHECK(reader.fresh() == 50);
    CHECK(reader.lost() == 0);

    // The interface fell behind: more was written than the ring holds.
    ring.write_to(150 + 5000);
    reader.poll(true);
    CHECK(reader.fresh() == kScopeMaxPairs);
    CHECK(reader.lost() == 5000 - kScopeMaxPairs);

    // A source switch: nothing of the old source is fresh, the next tick counts
    // from the new baseline.
    ring.copy.generation = 1;
    ring.write_to(5150 + 10);
    reader.poll(true);
    CHECK(reader.generationChanged());
    CHECK(reader.fresh() == 0);
    CHECK(reader.generation() == 1);
    ring.write_to(5150 + 40);
    reader.poll(true);
    CHECK(!reader.generationChanged());
    CHECK(reader.fresh() == 30);

    // A count that went backwards is a new engine, not a huge unsigned delta.
    ring.write_to(20);
    reader.poll(true);
    CHECK(reader.generationChanged());
    CHECK(reader.fresh() == 0);
    ring.write_to(25);
    reader.poll(true);
    CHECK(reader.fresh() == 5);

    // Stale after kStaleTicks without a new pair, not before.
    for (int i = 0; i < ScopeReader::kStaleTicks - 1; ++i) {
        reader.poll(true);
        CHECK(!reader.stale());
    }
    reader.poll(true);
    CHECK(reader.stale());
    CHECK(reader.fresh() == 0);
    ring.write_to(26);
    reader.poll(true);
    CHECK(!reader.stale());

    // A dead engine is stale at once and draws nothing, whatever the ring says.
    ring.write_to(30);
    reader.poll(false);
    CHECK(reader.stale());
    CHECK(reader.fresh() == 0);
    // Back again: only what was written since the last read counts.
    reader.poll(true);
    CHECK(reader.fresh() == 4);
    CHECK(!reader.stale());

    // No ring to read: stale, not an old picture.
    ring.ok = false;
    reader.poll(true);
    CHECK(reader.stale());
    CHECK(reader.fresh() == 0);

    // The source the ring reports is passed on.
    ring.ok = true;
    ring.copy.kind = MonitorKind::Track;
    ring.copy.source_id = 3;
    ring.copy.sample_rate = 48000;
    ring.copy.decimation = 4;
    ring.write_to(31);
    reader.poll(true);
    CHECK(reader.kind() == MonitorKind::Track);
    CHECK(reader.sourceId() == 3);
    CHECK(reader.sampleRate() == 48000);
    CHECK(reader.decimation() == 4);
    return 0;
}
