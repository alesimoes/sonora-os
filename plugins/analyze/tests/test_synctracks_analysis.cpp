// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks analysis (ADR-0353) on synthetic material with known offsets:
// a constant offset, a take that wanders (a cut at each change, none
// elsewhere), sustained bass and guitar-like tones with no quiet frame
// (synced, every join clean: level change under 1.5 dB, sample step under
// 2x), cut points just before an attack, low confidence left alone, and the
// reference chosen. Accuracy figures are printed for the report.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

#include "sonora/analyze/sync_tracks_report.h"
#include "sync_synth.h"
#include "synctracks/offsets.h"
#include "synctracks/onsets.h"
#include "synctracks/sync_pipeline.h"

using namespace sonora::analyze;
using namespace sonora::analyze::synctracks;
using namespace sync_synth;

namespace {

int g_failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                                 \
        }                                                                                 \
    } while (0)

constexpr double kBpm = 120.0;
constexpr double kSeconds = 16.0;
double g_worst_error_ms = 0.0;

class MemoryRenderer final : public UnitRenderer {
public:
    std::map<std::string, std::vector<float>> audio;
    double rate() const override { return kRate; }
    bool render(const UnitSpec& u, std::vector<float>& mono, std::string&) override {
        mono = audio[u.name];
        return true;
    }
};

std::vector<UnitSpec> specs(const MemoryRenderer& r) {
    std::vector<UnitSpec> v;
    std::uint64_t id = 1;
    for (const auto& a : r.audio) v.push_back({a.first, {id++}});
    return v;
}

// Sixteenths: the busiest, tightest unit, so Auto takes it as the reference.
std::vector<float> drums() {
    auto x = silence(kSeconds);
    add_drums(x, grid_times(kBpm, 4, 0.5, kSeconds, [](double) { return 0.0; }));
    return x;
}

const SyncUnit* unit(const SyncReport& r, const std::string& name) {
    for (const auto& u : r.units)
        if (u.name == name) {
            std::printf("  %s: %s, confidence %.2f, %zu stretch(es)%s%s\n", name.c_str(),
                        u.reference ? "reference" : u.applied ? "moves" : "left alone", u.confidence,
                        u.segments.size(), u.reason.empty() ? "" : ": ", u.reason.c_str());
            return &u;
        }
    return nullptr;
}

double ms(std::int64_t frames) { return 1000.0 * double(frames) / kRate; }

bool run(MemoryRenderer& r, SyncReport& out, const std::string& reference = "auto") {
    SyncSettings s;
    s.reference = reference;
    std::string error;
    const bool ok = run_sync(r, specs(r), s, nullptr, {}, out, error);
    if (!ok) std::fprintf(stderr, "run_sync: %s\n", error.c_str());
    return ok;
}

// Expected shift is minus the synthetic offset; records the error.
void check_offset(std::int64_t got, double offset_ms, double tol_ms) {
    const double err = std::fabs(ms(got) + offset_ms);
    g_worst_error_ms = std::max(g_worst_error_ms, err);
    std::printf("  offset %+7.2f ms, expected %+7.2f ms, error %.2f ms\n", ms(got), -offset_ms, err);
    CHECK(err <= tol_ms);
}

void check_joins_clean(const SyncUnit& u, const std::vector<double>& onsets) {
    for (const auto& j : u.joins) {
        std::printf("  join at %.3f s: crossfade %.1f ms %s, level %.2f dB, step %.2fx\n", double(j.at) / kRate,
                    ms(j.crossfade), j.transient ? "transient" : "sustained", j.level_db, j.jump);
        CHECK(j.level_db < 1.5);
        CHECK(j.jump < 2.0);
        CHECK(j.crossfade >= std::int64_t(0.003 * kRate) - 1);
        // Just before an attack: some true onset is 2 to 31 ms after the
        // join on the side that sounds it first. The other side's copy of
        // the attack comes later by the offsets' difference.
        bool before = false;
        for (double o : onsets) {
            const double first = o + double(std::min(j.left_offset, j.right_offset));
            const double lead = first - double(j.at);
            // 30 ms plus the onset detector's own latency (a few ms) against the
            // synthetic truth.
            before = before || (lead >= 0.001 * kRate && lead <= 0.036 * kRate);
        }
        CHECK(before);
    }
}

void test_constant_offset() {
    std::printf("constant offset: drums + clicks late by 7 ms\n");
    MemoryRenderer r;
    r.audio["drums"] = drums();
    auto c = silence(kSeconds);
    add_clicks(c, grid_times(kBpm, 2, 0.5, kSeconds, [](double) { return 7.0; }));
    r.audio["clicks"] = c;
    SyncReport rep;
    CHECK(run(r, rep));
    const SyncUnit* d = unit(rep, "drums");
    const SyncUnit* u = unit(rep, "clicks");
    CHECK(d && d->reference && !d->applied);
    CHECK(u && u->applied && u->segments.size() == 1 && u->joins.empty());
    if (u && !u->segments.empty()) check_offset(u->segments[0].offset, 7.0, 1.5);
    CHECK(rep.tempo_found && std::fabs(rep.bpm - kBpm) < 1.0);
    std::printf("  tempo %.2f bpm (confidence %.2f)\n", rep.bpm, rep.bpm_confidence);
}

void test_wandering_bass() {
    std::printf("wandering bass: +5 ms until 6 s, -8 ms after, sustained, no silence\n");
    MemoryRenderer r;
    r.audio["drums"] = drums();
    auto off = [](double s) { return s < 6.0 ? 5.0 : -8.0; };
    const auto times = grid_times(kBpm, 2, 0.5, kSeconds, off);
    auto b = silence(kSeconds);
    add_sustained(b, times, false, 55.0);
    r.audio["bass"] = b;
    SyncReport rep;
    CHECK(run(r, rep));
    const SyncUnit* u = unit(rep, "bass");
    CHECK(u && u->applied);
    if (!u) return;
    CHECK(u->segments.size() == 2);
    CHECK(u->joins.size() + 1 == u->segments.size());
    if (u->segments.size() == 2) {
        check_offset(u->segments[0].offset, 5.0, 1.5);
        check_offset(u->segments[1].offset, -8.0, 1.5);
        CHECK(std::fabs(double(u->joins[0].at) / kRate - 6.0) < 0.6);
        CHECK(!u->joins[0].transient || u->joins[0].crossfade <= std::int64_t(0.010 * kRate));
    }
    check_joins_clean(*u, times);
}

void test_wandering_guitar() {
    std::printf("guitar-like sustained tone, offset changes at 4, 8 and 12 s\n");
    MemoryRenderer r;
    r.audio["drums"] = drums();
    auto off = [](double s) { return s < 4.0 ? 0.0 : s < 8.0 ? 9.0 : s < 12.0 ? 3.0 : -6.0; };
    const auto times = grid_times(kBpm, 1, 0.5, kSeconds, off);
    auto g = silence(kSeconds);
    add_sustained(g, times, true, 110.0);
    r.audio["guitar"] = g;
    std::vector<Onset> og, od;
    detect_onsets(g, kRate, nullptr, og);
    detect_onsets(r.audio["drums"], kRate, nullptr, od);
    std::size_t strong = 0;
    for (const auto& o : og) strong += o.strength >= 0.3f;
    std::printf("  guitar onsets %zu (strong %zu), true %zu; drum onsets %zu\n", og.size(), strong, times.size(),
                od.size());
    SyncReport rep;
    CHECK(run(r, rep));
    const SyncUnit* u = unit(rep, "guitar");
    CHECK(u && u->applied);
    if (!u) return;
    CHECK(u->segments.size() == 4);
    const double want[] = {0.0, 9.0, 3.0, -6.0};
    for (std::size_t i = 0; i < u->segments.size() && i < 4; ++i) check_offset(u->segments[i].offset, want[i], 1.5);
    check_joins_clean(*u, times);
}

void test_low_confidence_left_alone() {
    std::printf("unrelated material: left alone\n");
    MemoryRenderer r;
    r.audio["drums"] = drums();
    auto x = silence(kSeconds);
    Lcg g{4242};
    std::vector<double> random;
    for (double t = 0.4; t < kSeconds - 0.5; t += 0.31 + 0.2 * std::fabs(g.next())) random.push_back(t * kRate);
    add_clicks(x, random);
    r.audio["loose"] = x;
    SyncReport rep;
    CHECK(run(r, rep));
    const SyncUnit* u = unit(rep, "loose");
    CHECK(u && !u->applied && !u->reason.empty());
    if (u) std::printf("  confidence %.2f: %s\n", u->confidence, u->reason.c_str());
}

void test_reference_named_and_report_round_trip() {
    MemoryRenderer r;
    r.audio["drums"] = drums();
    auto c = silence(kSeconds);
    add_clicks(c, grid_times(kBpm, 2, 0.5, kSeconds, [](double) { return -4.0; }));
    r.audio["clicks"] = c;
    SyncReport rep;
    CHECK(run(r, rep, "1"));  // ids follow the map's order: clicks is 1
    const SyncUnit* u = unit(rep, "clicks");
    CHECK(u && u->reference);
    const SyncUnit* d = unit(rep, "drums");
    CHECK(d && d->applied && !d->segments.empty());
    if (d && !d->segments.empty()) check_offset(d->segments[0].offset, 4.0, 1.5);
    std::string text, error;
    CHECK(sync_report_to_json(rep, text, error));
    SyncReport back;
    CHECK(parse_sync_report(text, back, error));
    CHECK(back.units.size() == rep.units.size());
    CHECK(!parse_sync_report("{\"pass\":\"sync-tracks\",\"schema\":2}", back, error));
}

}  // namespace

int main() {
    test_constant_offset();
    test_wandering_bass();
    test_wandering_guitar();
    test_low_confidence_left_alone();
    test_reference_named_and_report_round_trip();
    std::printf("worst offset error over the synthetic cases: %.2f ms\n", g_worst_error_ms);
    if (g_failures) std::fprintf(stderr, "%d check(s) failed\n", g_failures);
    return g_failures ? 1 : 0;
}
