// SPDX-License-Identifier: GPL-3.0-or-later
//
// The state block under a writer (ADR-0007 §4.1, 2026-10-12 update item 3):
// a snapshot is never torn, a starved or blocked read says "stale" and
// returns instead of spinning, a paced writer at the fastest rate measured
// clean does not starve a 60 Hz reader, peak cursors belong to each reader,
// and a block of another layout is refused. Run under TSan in CI.
#include "sonora/api/state_view.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include <sys/resource.h>

#include "sonora/api/state_block.h"

using namespace sonora::api;
using Clock = std::chrono::steady_clock;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

constexpr uint32_t kTracks = 64;

// Every field of publish k carries k, so a snapshot mixing two publishes
// shows as fields that disagree. With `inserts` false the insert slots stay
// at 0, as they do between faults and edits; the writer then stores none of
// them.
struct Publish {
    TransportFields t;
    std::vector<TrackFields> tracks;
    std::vector<float> peaks;
    bool inserts = true;

    explicit Publish(uint32_t n) : tracks(n), peaks(n, 0.0f) {}

    void fill(uint32_t k) {
        t.state = static_cast<TransportState>(k % 3);
        t.take = static_cast<int32_t>(k);
        t.playhead = uint64_t{k} * 1000;
        t.xruns = k;
        t.overruns = k;
        t.clock_steps = k;
        t.health_flags = k;
        t.inputs_connected = k;
        t.buffer_frames = k;
        t.compensation_frames = k;
        t.compensation_shortfall_frames = k;
        t.playback_misses = k;
        for (auto& tr : tracks) {
            tr.flags = k;
            tr.gain = static_cast<float>(k);
            tr.overruns = k;
            tr.clip_count = k;
            tr.latency_frames = k;
            if (!inserts) continue;
            for (InsertFields& in : tr.inserts) {
                in.flags = k;
                in.latency_frames = k;
                in.misses = k;
                in.worst_run_us = k;
                in.nonfinite = k;
                in.work_refused = k;
            }
        }
    }
};

bool consistent(const TransportSnapshot& s) {
    const auto k = static_cast<uint32_t>(s.take);
    return static_cast<uint32_t>(s.state) == k % 3 && s.playhead == uint64_t{k} * 1000 &&
           s.xruns == k && s.overruns == k && s.clock_steps == k && s.health_flags == k &&
           s.inputs_connected == k && s.buffer_frames == k && s.compensation_frames == k &&
           s.compensation_shortfall_frames == k && s.playback_misses == k;
}

// Only what the seqlock covers. The per-insert counters are words of their
// own, outside it, and a snapshot may pair them with the next publish.
bool inserts_carry(const TrackSnapshot& s, uint32_t k) {
    for (const InsertSnapshot& in : s.inserts) {
        if (in.flags != k || in.latency_frames != k) return false;
    }
    return true;
}

bool consistent(const TrackSnapshot& s) {
    return (inserts_carry(s, s.flags) || inserts_carry(s, 0)) &&
           s.gain == static_cast<float>(s.flags) && s.overruns == s.flags &&
           s.clip_count == s.flags && s.latency_frames == s.flags;
}

uint64_t context_switches() {
#ifdef RUSAGE_THREAD
    rusage u{};
    if (getrusage(RUSAGE_THREAD, &u) == 0) {
        return static_cast<uint64_t>(u.ru_nvcsw) + static_cast<uint64_t>(u.ru_nivcsw);
    }
#endif
    return 0;
}

struct Span {
    Clock::time_point from, to;
};

// A paced writer's publishes, and which of them the writer was stopped in.
//
// On a loaded host the scheduler takes the core from a writer mid-section,
// and every read in the meantime is stale, as it should be: that is the
// stale flag doing its job, not starvation. Wall-clock bars could not tell
// the two apart and failed CI when other builds shared the runner. So a
// stale tick must coincide with a publish the writer was switched out of,
// or that stayed open as long as a read waits on one (time a virtual
// machine's host took, which no switch count shows). A writer that starves
// its readers while it runs gets no such excuse.
//
// The excuse is sharp only on a quiet host. Any switch, however short,
// excuses every tick that overlaps the whole publish, and on a loaded host
// most publishes are switched out at some point; then it excuses nearly
// everything. check_60hz_reads therefore leans on bars no excuse touches.
struct PublishLog {
    std::vector<Span> stopped;
    std::size_t publishes = 0;

    void publish(StateWriter& w, const Publish& p) {
        const uint64_t switches = context_switches();
        const auto from = Clock::now();
        w.publish(p.t, p.tracks.data(), p.peaks.data());
        const auto to = Clock::now();
        ++publishes;
        if (context_switches() != switches ||
            to - from >= std::chrono::nanoseconds(StateView::kMaxReadWaitNs)) {
            stopped.push_back({from, to});
        }
    }

    // Stale ticks that no stopped publish overlaps. Read after the writer
    // has joined.
    int unexplained(const std::vector<Span>& stale_ticks) const {
        int n = 0;
        for (const Span& t : stale_ticks) {
            bool explained = false;
            for (const Span& s : stopped) {
                explained = explained || (s.from <= t.to && t.from <= s.to);
            }
            if (!explained) ++n;
        }
        return n;
    }
};

// The bars a 60 Hz reader is held to against a paced writer, however
// loaded the host. Under TSan with twice as many busy threads as cores, up
// to 32 of 60 ticks were stale and a frame read came through on about 4
// retries; a reader that never gets past a running writer has no fresh
// ticks at all.
constexpr std::size_t kMinFreshPercent = 25;
constexpr uint64_t kRetriesPerRead = 8;

void check_60hz_reads(const char* what, const PublishLog& log,
                      const std::vector<Span>& stale_ticks, std::size_t ticks, uint64_t reads,
                      const StateView& v) {
    // Reads come through. A reader that went stale against a running writer
    // fails here whatever the excuse says.
    CHECK((ticks - stale_ticks.size()) * 100 >= ticks * kMinFreshPercent);
    // And without spinning. A read that came through retried only around
    // the section it met, and most met none; a stale one may have used all
    // its retries.
    CHECK(v.retries() <= kRetriesPerRead * reads +
                             uint64_t{StateView::kMaxRetries} * v.stale_reads());
    if (log.stopped.size() * 2 > log.publishes) {
        std::printf("  %s: inconclusive for starvation, %zu of %zu publishes switched out; "
                    "held to the fresh-tick and retry bars only\n",
                    what, log.stopped.size(), log.publishes);
        return;
    }
    CHECK(log.unexplained(stale_ticks) == 0);
}

void attach_refusals() {
    StateBlockMemory mem(4);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), 4, 2, 10'000'000));
    StateView v;
    std::string error;
    CHECK(v.attach(mem.data(), mem.bytes(), error));
    CHECK(v.track_count() == 2);
    CHECK(!v.attach(mem.data(), mem.bytes() - 1, error));
    CHECK(error.find("size") != std::string::npos);
    CHECK(!v.attached());
    CHECK(!v.attach(nullptr, mem.bytes(), error));

    auto* h = static_cast<StateHeader*>(mem.data());
    h->layout_version = kStateLayoutVersion + 1;
    CHECK(!v.attach(mem.data(), mem.bytes(), error));
    CHECK(error.find("layout version " + std::to_string(kStateLayoutVersion + 1)) !=
          std::string::npos);
    h->layout_version = kStateLayoutVersion;
    h->magic = 0;
    CHECK(!v.attach(mem.data(), mem.bytes(), error));
    CHECK(error.find("not an engine state block") != std::string::npos);

    // Misaligned or short memory is refused by the writer too.
    StateWriter w2;
    CHECK(!w2.init(static_cast<unsigned char*>(mem.data()) + 8, mem.bytes() - 8, 2, 2, 1));
    CHECK(!w2.init(mem.data(), mem.bytes(), 4, 5, 1));
    // A detached view reads stale, never garbage.
    StateView none;
    CHECK(none.transport().stale);
    CHECK(none.take_peak(0) == 0.0f);
    CHECK(!none.engine_alive(0));
}

// A writer that stops inside its section: the reader gives up after its
// bounded retries and says stale, in bounded time, rather than spin.
void blocked_writer_reads_stale() {
    StateBlockMemory mem(kTracks);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), kTracks, kTracks, 1'000'000));
    Publish p(kTracks);
    p.fill(5);
    w.publish(p.t, p.tracks.data(), p.peaks.data());
    StateView v;
    std::string error;
    CHECK(v.attach(mem.data(), mem.bytes(), error));
    CHECK(!v.transport().stale);
    CHECK(v.transport().take == 5);

    w.begin_write_for_test();
    const auto t0 = Clock::now();
    const TransportSnapshot s = v.transport();
    const auto first = Clock::now() - t0;
    // A writer that never finishes (one that died mid-section, after M7)
    // costs the first read its retries and every later read nothing, so a
    // tick that reads 64 tracks is not 64 times as slow.
    const uint64_t retries = v.retries();
    const auto t1 = Clock::now();
    TrackSnapshot ts;
    for (uint32_t i = 0; i < kTracks; ++i) ts = v.track(i);
    const auto rest = Clock::now() - t1;
    CHECK(s.stale);
    CHECK(s.take == 0 && s.playhead == 0);   // the stale snapshot shows nothing
    CHECK(ts.stale);
    CHECK(v.stale_reads() == 1 + kTracks);
    // Counted, not timed: the later reads did not retry at all.
    CHECK(v.retries() == retries);
    // kMaxReadWaitNs and one late wake-up. Without the time bound each of
    // the 48 sleeps could wake late, and on a loaded runner did, to 51 ms.
    CHECK(first < std::chrono::milliseconds(50));
    std::printf("  blocked writer: first read stale after %.3f ms, %u more in %.3f ms\n",
                std::chrono::duration<double, std::milli>(first).count(), kTracks,
                std::chrono::duration<double, std::milli>(rest).count());
    w.finish_write_for_test();
    CHECK(!v.transport().stale);
}

// Unpaced: the worst case. The reader may be told stale; it must never be
// handed a torn snapshot.
void never_torn_unpaced() {
    StateBlockMemory mem(kTracks);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), kTracks, kTracks, 0));
    // Before the reader starts: the block as init leaves it (gain 1, all
    // else 0) is valid, but not a publish that consistent() can check.
    Publish first(kTracks);
    first.fill(1);
    w.publish(first.t, first.tracks.data(), first.peaks.data());
    std::atomic<bool> stop{false};
    std::thread writer([&]() {
        Publish p(kTracks);
        for (uint32_t k = 2; !stop.load(std::memory_order_relaxed); ++k) {
            p.fill(k);
            w.publish(p.t, p.tracks.data(), p.peaks.data());
        }
    });
    StateView v;
    std::string error;
    CHECK(v.attach(mem.data(), mem.bytes(), error));
    uint64_t reads = 0, stale = 0, torn = 0;
    const auto end = Clock::now() + std::chrono::milliseconds(400);
    while (Clock::now() < end) {
        const TransportSnapshot s = v.transport();
        ++reads;
        if (s.stale) {
            ++stale;
        } else if (!consistent(s)) {
            ++torn;
        }
        const TrackSnapshot t = v.track(static_cast<uint32_t>(reads % kTracks));
        if (!t.stale && !consistent(t)) ++torn;
    }
    stop = true;
    writer.join();
    CHECK(torn == 0);
    CHECK(reads > 0);
    std::printf("  unpaced writer: %llu reads, %llu stale, %llu torn\n",
                static_cast<unsigned long long>(reads), static_cast<unsigned long long>(stale),
                static_cast<unsigned long long>(torn));
}

// The regression the 2026-10-12 measurement asked for: a writer paced at
// the fastest rate measured clean (1 kHz) does not starve a 60 Hz reader.
// An unpaced republish loop starved one to a p99 of 41 ms.
void paced_writer_does_not_starve_a_60hz_reader() {
    StateBlockMemory mem(kTracks);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), kTracks, kTracks, 1'000'000));
    Publish first(kTracks);
    first.inserts = false;
    first.fill(1);
    w.publish(first.t, first.tracks.data(), first.peaks.data());
    std::atomic<bool> stop{false};
    PublishLog log;
    std::thread writer([&]() {
        Publish p(kTracks);
        p.inserts = false;
        auto next = Clock::now();
        for (uint32_t k = 2; !stop.load(std::memory_order_relaxed); ++k) {
            p.fill(k);
            for (uint32_t i = 0; i < kTracks; ++i) p.peaks[i] = static_cast<float>(k % 7) / 8;
            log.publish(w, p);
            next += std::chrono::microseconds(1000);
            std::this_thread::sleep_until(next);
        }
    });
    StateView v;
    std::string error;
    CHECK(v.attach(mem.data(), mem.bytes(), error));
    int ticks = 0, stale = 0, torn = 0;
    std::vector<Span> stale_ticks;
    Clock::duration worst{};
    auto next = Clock::now();
    for (; ticks < 60; ++ticks) {
        const auto t0 = Clock::now();
        const int stale_before = stale;
        const TransportSnapshot s = v.transport();
        if (s.stale) ++stale;
        if (!s.stale && !consistent(s)) ++torn;
        for (uint32_t i = 0; i < kTracks; ++i) {
            const TrackSnapshot t = v.track(i);
            if (t.stale) ++stale;
            if (!t.stale && !consistent(t)) ++torn;
            (void)v.take_peak(i);
        }
        const auto t1 = Clock::now();
        if (stale != stale_before) stale_ticks.push_back({t0, t1});
        worst = std::max(worst, t1 - t0);
        next += std::chrono::microseconds(16667);
        std::this_thread::sleep_until(next);
    }
    stop = true;
    writer.join();
    CHECK(torn == 0);
    // One frame's worth of reads, 65 of them, 60 times: none stale unless
    // the scheduler stopped the writer inside a publish.
    check_60hz_reads("paced", log, stale_ticks, static_cast<std::size_t>(ticks),
                     uint64_t{60} * (kTracks + 1), v);
    // The tick's time is not checked: it is mostly the reader's own
    // scheduling, and a read's own wait is bounded (blocked_writer_reads_stale).
    std::printf("  paced 1 kHz writer, 60 Hz reader: %d ticks, %d stale reads in %zu ticks, "
                "%zu of %zu publishes stopped, %llu retries, worst tick %.3f ms\n",
                ticks, stale, stale_ticks.size(), log.stopped.size(), log.publishes,
                static_cast<unsigned long long>(v.retries()),
                std::chrono::duration<double, std::milli>(worst).count());
}

// Checklist 4's load: every running insert's misses and worst run move on
// most publishes. Those counters sit outside the seqlock, so a slot that
// only counts is not stored inside the section a reader retries around,
// and a 60 Hz reader is not starved as it was when every slot was stored on
// every publish (rt-engineer review of #46). Counters only ever rise.
void counter_churn_does_not_starve_a_60hz_reader() {
    StateBlockMemory mem(kTracks);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), kTracks, kTracks, 1'000'000));
    const auto fill = [](Publish& p, uint32_t k) {
        p.fill(k);
        for (TrackFields& tr : p.tracks) {
            for (InsertFields& in : tr.inserts) {
                in.flags = kInsertPresent | kInsertActive | kInsertRunning;
                in.latency_frames = 64;
                in.misses = k;
                in.worst_run_us = k;
                in.nonfinite = k;
                in.work_refused = k;
            }
        }
    };
    Publish first(kTracks);
    first.inserts = false;
    fill(first, 1);
    w.publish(first.t, first.tracks.data(), first.peaks.data());
    std::atomic<bool> stop{false};
    PublishLog log;
    std::thread writer([&]() {
        Publish p(kTracks);
        p.inserts = false;
        auto next = Clock::now();
        for (uint32_t k = 2; !stop.load(std::memory_order_relaxed); ++k) {
            fill(p, k);
            log.publish(w, p);
            next += std::chrono::microseconds(1000);
            std::this_thread::sleep_until(next);
        }
    });
    StateView v;
    std::string error;
    CHECK(v.attach(mem.data(), mem.bytes(), error));
    StateFrame f;
    int stale = 0, torn = 0, backwards = 0;
    std::vector<Span> stale_ticks;
    std::vector<uint32_t> last(kTracks, 0);
    auto next = Clock::now();
    for (int tick = 0; tick < 60; ++tick) {
        const auto t0 = Clock::now();
        v.frame(f);
        if (f.transport.stale) {
            ++stale;
            stale_ticks.push_back({t0, Clock::now()});
        } else {
            for (uint32_t i = 0; i < kTracks; ++i) {
                const InsertSnapshot& in = f.tracks[i].inserts[kInsertSlots - 1];
                if (in.latency_frames != 64 || !in.present()) ++torn;
                if (in.misses < last[i]) ++backwards;
                last[i] = std::max(last[i], in.misses);
            }
        }
        next += std::chrono::microseconds(16667);
        std::this_thread::sleep_until(next);
    }
    stop = true;
    writer.join();
    CHECK(torn == 0);
    CHECK(backwards == 0);
    check_60hz_reads("counters", log, stale_ticks, 60, 60, v);
    CHECK(last[0] > 1);
    std::printf("  counters moving on every publish, 60 Hz frames: %d stale, %zu of %zu "
                "publishes stopped, %llu retries\n",
                stale, log.stopped.size(), log.publishes,
                static_cast<unsigned long long>(v.retries()));
}

// A frame is one publish: the transport and every track read under one
// seqlock section. Reading them one call each, a tick could draw track 1's
// arm state from one publish beside a transport from the next. Unpaced, the
// writer may make every frame stale (it does under TSan); it must never make
// one mixed. Paced at 1 kHz, the fastest rate measured clean, frames come
// through.
void frames_against(bool paced, uint64_t& reads, uint64_t& stale, uint64_t& mixed,
                    bool& kept) {
    StateBlockMemory mem(kTracks);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), kTracks, kTracks, paced ? 1'000'000 : 0));
    Publish first(kTracks);
    first.fill(1);
    w.publish(first.t, first.tracks.data(), first.peaks.data());
    std::atomic<bool> stop{false};
    std::thread writer([&]() {
        Publish p(kTracks);
        auto next = Clock::now();
        for (uint32_t k = 2; !stop.load(std::memory_order_relaxed); ++k) {
            p.fill(k);
            w.publish(p.t, p.tracks.data(), p.peaks.data());
            if (paced) {
                next += std::chrono::microseconds(1000);
                std::this_thread::sleep_until(next);
            }
        }
    });
    StateView v;
    std::string error;
    CHECK(v.attach(mem.data(), mem.bytes(), error));
    StateFrame f;
    v.frame(f);
    CHECK(f.tracks.size() == kTracks);
    const TrackSnapshot* storage = f.tracks.data();
    reads = stale = mixed = 0;
    kept = true;
    const auto end = Clock::now() + std::chrono::milliseconds(200);
    while (Clock::now() < end) {
        v.frame(f);
        ++reads;
        kept = kept && f.tracks.data() == storage;
        if (f.transport.stale) {
            ++stale;
            for (const TrackSnapshot& t : f.tracks) kept = kept && t.stale;
            continue;
        }
        bool one = consistent(f.transport);
        for (const TrackSnapshot& t : f.tracks) {
            one = one && !t.stale && consistent(t) &&
                  t.flags == static_cast<uint32_t>(f.transport.take);
        }
        if (!one) ++mixed;
    }
    stop = true;
    writer.join();

    if (!paced) {
        // A writer stopped mid-section: the frame is stale, every part of it.
        w.begin_write_for_test();
        v.frame(f);
        CHECK(f.transport.stale);
        for (const TrackSnapshot& t : f.tracks) CHECK(t.stale);
        w.finish_write_for_test();
        v.frame(f);
        CHECK(!f.transport.stale);
    }
}

void frame_is_one_publish() {
    uint64_t reads = 0, stale = 0, mixed = 0;
    bool kept = false;
    frames_against(false, reads, stale, mixed, kept);
    CHECK(mixed == 0);
    // Sized once: a tick that keeps its frame does not allocate.
    CHECK(kept);
    std::printf("  frames, unpaced writer: %llu read, %llu stale, %llu mixed\n",
                static_cast<unsigned long long>(reads), static_cast<unsigned long long>(stale),
                static_cast<unsigned long long>(mixed));
    frames_against(true, reads, stale, mixed, kept);
    CHECK(mixed == 0);
    CHECK(kept);
    CHECK(reads > stale);
    std::printf("  frames, 1 kHz writer: %llu read, %llu stale, %llu mixed\n",
                static_cast<unsigned long long>(reads), static_cast<unsigned long long>(stale),
                static_cast<unsigned long long>(mixed));

    // A detached view: stale, and no tracks.
    StateFrame f;
    StateView none;
    none.frame(f);
    CHECK(f.transport.stale && f.tracks.empty());
}

void publish_peaks(StateWriter& w, uint32_t n, float peak) {
    Publish p(n);
    p.fill(1);
    for (auto& x : p.peaks) x = peak;
    w.publish(p.t, p.tracks.data(), p.peaks.data());
}

void peak_cursors_are_per_reader() {
    StateBlockMemory mem(2);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), 2, 2, 10'000'000));
    StateView a, b;
    std::string error;
    CHECK(a.attach(mem.data(), mem.bytes(), error));
    CHECK(b.attach(mem.data(), mem.bytes(), error));
    CHECK(a.take_peak(0) == 0.0f);   // nothing published yet

    publish_peaks(w, 2, 0.1f);
    publish_peaks(w, 2, 0.5f);
    publish_peaks(w, 2, 0.2f);
    CHECK(a.take_peak(0) == 0.5f);
    // A's read took nothing from B.
    publish_peaks(w, 2, 0.3f);
    CHECK(b.take_peak(0) == 0.5f);
    CHECK(a.take_peak(0) == 0.3f);
    CHECK(a.take_peak(0) == 0.0f);   // nothing new since
    CHECK(b.take_peak(0) == 0.0f);
    // Per track as well as per reader.
    CHECK(a.take_peak(1) == 0.5f);

    // A copy is a second reader at the same position.
    publish_peaks(w, 2, 0.7f);
    StateView c = a;
    CHECK(a.take_peak(0) == 0.7f);
    CHECK(c.take_peak(0) == 0.7f);

    // A reader that attaches late is not shown the past.
    StateView late;
    CHECK(late.attach(mem.data(), mem.bytes(), error));
    CHECK(late.take_peak(0) == 0.0f);

    // NaN never wins; a full-scale over does.
    publish_peaks(w, 2, std::numeric_limits<float>::quiet_NaN());
    publish_peaks(w, 2, 1.25f);
    CHECK(late.take_peak(0) == 1.25f);

    // A reader a whole ring behind gets the newest kPeakSlots, not garbage.
    publish_peaks(w, 2, 0.9f);
    for (uint32_t i = 0; i < kPeakSlots; ++i) publish_peaks(w, 2, 0.25f);
    CHECK(late.take_peak(0) == 0.25f);
    // Out of range is silence, not a read past the block.
    CHECK(late.take_peak(2) == 0.0f);
    CHECK(late.track(2).stale);
}

void heartbeat() {
    StateBlockMemory mem(1);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), 1, 1, 10'000'000));
    StateView v;
    std::string error;
    CHECK(v.attach(mem.data(), mem.bytes(), error));
    const uint64_t s = 1'000'000'000;
    const uint64_t timeout = StateView::kMinAliveTimeoutNs;
    CHECK(!v.engine_alive(s));                  // never published
    publish_peaks(w, 1, 0.0f);
    CHECK(v.engine_alive(s + 1));
    CHECK(v.engine_alive(s + timeout / 2));     // still within the timeout
    CHECK(!v.engine_alive(s + 1 + timeout));    // stood still too long
    publish_peaks(w, 1, 0.0f);
    CHECK(v.engine_alive(s + 2 * timeout));     // beating again
    // A slow publisher gets a longer timeout: ten of its periods.
    StateBlockMemory slow_mem(1);
    StateWriter slow;
    CHECK(slow.init(slow_mem.data(), slow_mem.bytes(), 1, 1, 100'000'000));
    StateView sv;
    CHECK(sv.attach(slow_mem.data(), slow_mem.bytes(), error));
    publish_peaks(slow, 1, 0.0f);
    CHECK(sv.engine_alive(s));
    CHECK(sv.engine_alive(s + 900'000'000));
    CHECK(!sv.engine_alive(s + 1'000'000'000));
}

// Layout 2: each insert slot of each track reads back as its own, slot A
// first, through track() and frame() alike.
void insert_slots_by_track() {
    StateBlockMemory mem(3);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), 3, 3, 10'000'000));
    Publish p(3);
    p.fill(0);
    for (uint32_t t = 0; t < 3; ++t) {
        for (uint32_t k = 0; k < kInsertSlots; ++k) {
            InsertFields& in = p.tracks[t].inserts[k];
            in.flags = kInsertPresent | (k % 2 == 0 ? kInsertActive : 0u);
            in.latency_frames = 100 * t + k;
            in.misses = 1000 * t + k;
            in.worst_run_us = 7 + k;
            in.nonfinite = t;
            in.work_refused = 3 * t + k;
        }
    }
    p.t.compensation_frames = 2048;
    p.t.compensation_shortfall_frames = 64;
    w.publish(p.t, p.tracks.data(), p.peaks.data());

    StateView v;
    std::string error;
    CHECK(v.attach(mem.data(), mem.bytes(), error));
    StateFrame f;
    v.frame(f);
    CHECK(!f.transport.stale);
    CHECK(f.transport.compensation_frames == 2048);
    CHECK(f.transport.compensation_shortfall_frames == 64);
    for (uint32_t t = 0; t < 3; ++t) {
        const TrackSnapshot one = v.track(t);
        for (uint32_t k = 0; k < kInsertSlots; ++k) {
            const InsertSnapshot& a = f.tracks[t].inserts[k];
            const InsertSnapshot& b = one.inserts[k];
            CHECK(a.present() && b.present() && !a.faulted());
            CHECK(((a.flags & kInsertActive) != 0) == (k % 2 == 0));
            CHECK(a.latency_frames == 100 * t + k && b.latency_frames == a.latency_frames);
            CHECK(a.misses == 1000 * t + k && a.worst_run_us == 7 + k && a.nonfinite == t);
            CHECK(a.work_refused == 3 * t + k && b.work_refused == a.work_refused);
        }
    }

    // The writer stores only slots that changed; none may be missed. One
    // field of one slot moves, then moves back, then nothing moves.
    const InsertFields before = p.tracks[1].inserts[3];
    p.tracks[1].inserts[3].misses += 1;
    w.publish(p.t, p.tracks.data(), p.peaks.data());
    CHECK(v.track(1).inserts[3].misses == before.misses + 1);
    CHECK(v.track(1).inserts[2].misses == 1002 && v.track(2).inserts[3].misses == 2003);
    p.tracks[1].inserts[3] = before;
    w.publish(p.t, p.tracks.data(), p.peaks.data());
    CHECK(v.track(1).inserts[3].misses == before.misses);
    w.publish(p.t, p.tracks.data(), p.peaks.data());
    CHECK(v.track(1).inserts[3].misses == before.misses && v.track(1).inserts[3].present());
    // A slot emptied reads as empty.
    p.tracks[0].inserts[0] = InsertFields{};
    w.publish(p.t, p.tracks.data(), p.peaks.data());
    CHECK(!v.track(0).inserts[0].present() && v.track(0).inserts[0].latency_frames == 0);
}

// Layout 5 (ADR-0009 update of 2026-11-01): "Locating…", the playback miss
// count and the monitor bus's peaks, each side with its own cursor per
// reader.
void layout_5_fields() {
    StateBlockMemory mem(1);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), 1, 1, 10'000'000));
    StateView a, b;
    std::string error;
    CHECK(a.attach(mem.data(), mem.bytes(), error));
    CHECK(b.attach(mem.data(), mem.bytes(), error));
    CHECK(a.take_bus_peak(0) == 0.0f && a.take_bus_peak(1) == 0.0f);

    Publish p(1);
    p.fill(0);
    p.t.transport_flags = kTransportLocating;
    p.t.playback_misses = 3;
    const float bus[2] = {0.5f, 0.25f};
    w.publish(p.t, p.tracks.data(), p.peaks.data(), bus);
    StateFrame f;
    a.frame(f);
    CHECK(!f.transport.stale);
    CHECK((f.transport.transport_flags & kTransportLocating) != 0);
    CHECK(f.transport.playback_misses == 3);
    CHECK(a.transport().playback_misses == 3);

    const float louder[2] = {0.75f, 0.125f};
    w.publish(p.t, p.tracks.data(), p.peaks.data(), louder);
    CHECK(a.take_bus_peak(0) == 0.75f);
    CHECK(a.take_bus_peak(1) == 0.25f);
    CHECK(a.take_bus_peak(0) == 0.0f);
    // B's cursors are its own, and so is each side's.
    CHECK(b.take_bus_peak(1) == 0.25f);
    CHECK(b.take_bus_peak(0) == 0.75f);
    // The track ring is apart from the bus's.
    CHECK(a.take_peak(0) == 0.0f);

    // A writer with no bus publishes silence, tagged, so a reader never
    // takes an older tick's value from the slot.
    for (uint32_t i = 0; i < kPeakSlots; ++i) w.publish(p.t, p.tracks.data(), p.peaks.data());
    CHECK(a.take_bus_peak(0) == 0.0f && b.take_bus_peak(1) == 0.0f);
    w.publish(p.t, p.tracks.data(), p.peaks.data(), bus);
    CHECK(a.take_bus_peak(0) == 0.5f);
    CHECK(a.take_bus_peak(2) == 0.0f);   // no third side, and no read past the rings

    p.t.transport_flags = 0;
    w.publish(p.t, p.tracks.data(), p.peaks.data());
    CHECK((a.transport().transport_flags & kTransportLocating) == 0);
    StateView none;
    CHECK(none.take_bus_peak(0) == 0.0f);
}

// Layout 7 (ADR-0013 amendment of 2026-11-03): each track's post-fader peak,
// left and right, in rings apart from its input peak, a cursor per reader,
// per track and per side.
void layout_7_post_fader_peaks() {
    CHECK(kStateLayoutVersion >= 7);
    StateBlockMemory mem(2);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), 2, 2, 10'000'000));
    StateView a, b;
    std::string error;
    CHECK(a.attach(mem.data(), mem.bytes(), error));
    CHECK(b.attach(mem.data(), mem.bytes(), error));
    CHECK(a.take_post_peak(0, 0) == 0.0f);

    Publish p(2);
    p.fill(0);
    p.peaks = {0.0f, 0.0f};   // an unarmed track playing back: no input
    const float post[4] = {0.5f, 0.25f, 0.0f, 0.125f};
    w.publish(p.t, p.tracks.data(), p.peaks.data(), nullptr, post);
    const float louder[4] = {0.75f, 0.0f, 0.0f, 0.0f};
    w.publish(p.t, p.tracks.data(), p.peaks.data(), nullptr, louder);
    CHECK(a.take_post_peak(0, 0) == 0.75f);
    CHECK(a.take_post_peak(0, 1) == 0.25f);
    CHECK(a.take_post_peak(1, 0) == 0.0f);
    CHECK(a.take_post_peak(1, 1) == 0.125f);
    CHECK(a.take_post_peak(0, 0) == 0.0f);   // nothing new since
    CHECK(b.take_post_peak(0, 0) == 0.75f);  // A took nothing from B
    // The input ring and the bus are apart from the post-fader rings.
    CHECK(a.take_peak(0) == 0.0f);
    CHECK(a.take_bus_peak(0) == 0.0f);

    // A writer with no post-fader peaks publishes silence, tagged.
    for (uint32_t i = 0; i < kPeakSlots; ++i) w.publish(p.t, p.tracks.data(), p.peaks.data());
    CHECK(b.take_post_peak(0, 1) == 0.0f && b.take_post_peak(1, 1) == 0.0f);
    w.publish(p.t, p.tracks.data(), p.peaks.data(), nullptr, post);
    CHECK(b.take_post_peak(0, 0) == 0.5f);
    // Out of range is silence, not a read past the block.
    CHECK(b.take_post_peak(0, 2) == 0.0f);
    CHECK(b.take_post_peak(2, 0) == 0.0f);
    StateView none;
    CHECK(none.take_post_peak(0, 0) == 0.0f);
}

// Layout 8 (ADR-0013 amendment of 2026-11-03): the loudness of the master and
// of each track, none-yet until published, a view per reader, nothing read
// past the tracks or from a view with no block.
void layout_8_meters() {
    // Layout 10 (ADR-0244) keeps layout 8's meters as they were.
    CHECK(kStateLayoutVersion >= 8);
    StateBlockMemory mem(2);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), 2, 2, 10'000'000));
    StateView a, b;
    std::string error;
    CHECK(a.attach(mem.data(), mem.bytes(), error));
    CHECK(b.attach(mem.data(), mem.bytes(), error));
    CHECK(a.master_meter().momentary == -200.0f);
    CHECK(a.track_meter(1).integrated == -200.0f);
    CHECK(a.track_meter(1).nonfinite == 0);

    MeterFields master;
    master.momentary = -14.5f;
    master.short_term = -15.0f;
    master.integrated = -16.25f;
    master.range_lu = 7.0f;
    master.true_peak_max_db = -1.5f;
    master.nonfinite = 4;
    MeterFields tracks[2];
    tracks[1].momentary = -30.0f;
    tracks[1].max_short_term = -20.0f;
    w.publish_meters(&master, tracks);
    CHECK(a.master_meter().momentary == -14.5f);
    CHECK(a.master_meter().integrated == -16.25f);
    CHECK(a.master_meter().range_lu == 7.0f);
    CHECK(a.master_meter().true_peak_max_db == -1.5f);
    CHECK(a.master_meter().nonfinite == 4);
    CHECK(b.master_meter().short_term == -15.0f);
    CHECK(a.track_meter(0).momentary == -200.0f);
    CHECK(a.track_meter(1).momentary == -30.0f);
    CHECK(a.track_meter(1).max_short_term == -20.0f);
    CHECK(a.track_meter(2).momentary == -200.0f);   // past the tracks

    // A null master or tracks leaves what was written.
    w.publish_meters(nullptr, nullptr);
    CHECK(a.master_meter().momentary == -14.5f);
    StateView none;
    CHECK(none.master_meter().momentary == -200.0f);
    CHECK(none.track_meter(0).momentary == -200.0f);
}

}  // namespace

int main() {
    attach_refusals();
    insert_slots_by_track();
    layout_5_fields();
    layout_7_post_fader_peaks();
    layout_8_meters();
    blocked_writer_reads_stale();
    never_torn_unpaced();
    paced_writer_does_not_starve_a_60hz_reader();
    counter_churn_does_not_starve_a_60hz_reader();
    frame_is_one_publish();
    peak_cursors_are_per_reader();
    heartbeat();
    if (failures) return EXIT_FAILURE;
    std::printf("api state view: ok\n");
    return EXIT_SUCCESS;
}
