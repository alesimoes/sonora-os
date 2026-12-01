// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, group units and what is left alone (validation S16 to S19;
// design 4.5, 7.5, 8.6 and section 10).
#include <cmath>
#include <cstdio>

#include "sync_scenes.h"

using namespace sync_test;

namespace {

// Argmax of the cross-correlation of two signals within +-10 ms.
std::int64_t lag_between(const std::vector<double>& a, const std::vector<double>& b) {
    const std::int64_t span = std::int64_t(0.01 * kRate);
    std::int64_t best = 0;
    double bv = -1e300;
    for (std::int64_t l = -span; l <= span; ++l) {
        double s = 0.0;
        for (std::int64_t t = span; t + span < std::int64_t(a.size()); t += 2) s += a[std::size_t(t)] * b[std::size_t(t + l)];
        if (std::fabs(s) > bv) bv = std::fabs(s), best = l;
    }
    return best;
}

void s16() {
    std::printf("S16: four mics of a jittered kit as one unit (delays 0, 0.4, 2.9, 7.1 ms; third inverted)\n");
    const Scene sc = make_scene();
    Kit k = kit(sc.beats);
    jitter(k.kick, 10.0, 30.0, 161);
    jitter(k.snare, 10.0, 30.0, 162);
    jitter(k.hat, 10.0, 30.0, 163);
    auto src = silence(sc.seconds);
    kit_signal(src, k, 7);
    const double delay[] = {0.0, 0.4, 2.9, 7.1}, gain[] = {0.0, -6.0, -12.0, -3.0};
    std::vector<std::vector<float>> mics;
    for (int m = 0; m < 4; ++m) mics.push_back(mic(src, delay[m], gain[m], m == 2));
    Renderer r;
    r.add("ref", render_notes(Material::click, sixteenths(sc.beats), sc.seconds, 1));
    r.add("drums", mics);
    const Run run1 = run(r, with_reference(r, "ref"));
    describe(run1, "drums");
    const SyncUnit* u = run1.unit("drums");
    CHECK(u && u->applied && u->track_ids.size() == 4);
    if (!u) return;
    std::vector<std::vector<double>> before, after;
    for (const auto& x : mics) before.emplace_back(x.begin(), x.end()), after.push_back(virtual_apply(x, *u));
    // I2 as the designer restated it (validation section 4, ruling
    // 2026-12-01): y_m(t) = g * y_0(t - delay) exactly wherever no fade
    // touches [t - delay, t]; where one does, the two see the fade at
    // positions delay apart, so the difference is bounded by
    // min(1, c * delay / L) * |g| * (|a| + |b|), a and b member 0's two sides
    // and c the fade's largest gain slope (1 linear, pi/2 equal power and
    // S-curve).
    const auto fade_of = [&](std::int64_t lo, std::int64_t hi) -> const SyncJoin* {
        for (const auto& j : u->joins) {
            const std::int64_t a0 = j.at - j.crossfade / 2;
            if (a0 <= hi && a0 + j.crossfade > lo) return &j;
        }
        return nullptr;
    };
    for (int m = 1; m < 4; ++m) {
        const std::int64_t lb = lag_between(before[0], before[std::size_t(m)]);
        const std::int64_t la = lag_between(after[0], after[std::size_t(m)]);
        std::printf("    member %d: lag %lld frames before, %lld after\n", m, (long long)lb, (long long)la);
        CHECK(lb == la);
        const double g = std::pow(10.0, gain[m] / 20.0) * (m == 2 ? -1.0 : 1.0);
        const std::int64_t d = std::int64_t(frames(delay[m]));
        double worst = 0.0, worst_fade = 0.0;
        for (std::int64_t t = d; t < std::int64_t(after[0].size()); ++t) {
            const double diff = std::fabs(after[std::size_t(m)][std::size_t(t)] - g * after[0][std::size_t(t - d)]);
            const SyncJoin* j = fade_of(t - d, t);
            if (!j) {
                worst = std::max(worst, diff);
                continue;
            }
            const double c = j->shape == SyncFade::linear ? 1.0 : 0.5 * sync_synth::kPi;
            const double a = sample(mics[0], t - d - j->left_offset), b = sample(mics[0], t - d - j->right_offset);
            const double bound = std::min(1.0, c * double(d) / double(std::max<std::int64_t>(1, j->crossfade))) *
                                 std::fabs(g) * (std::fabs(a) + std::fabs(b));
            worst_fade = std::max(worst_fade, diff - bound);
        }
        std::printf("    member %d: largest |y_m(t) - g * y_0(t - delay)| %.2e outside fades, %.2e over the bound inside\n", m,
                    worst, worst_fade);
        CHECK(worst_fade <= 1e-6);
        CHECK(worst <= 1e-6);
    }
}

void s17() {
    std::printf("S17: a pair whose second track is the first inverted (the sum is silence)\n");
    const Scene sc = make_scene();
    Notes n = bassline(sc.beats, 6);
    levels(n, 6.0, 62);
    jitter(n, 12.0, 40.0, 61);
    const auto x = render_notes(Material::burst, n, sc.seconds, 5);
    Renderer r;
    r.add("kit", sc.ref);
    r.add("pair", std::vector<std::vector<float>>{x, mic(x, 0.0, 0.0, true)});
    const Run run1 = run(r, with_reference(r, "kit"));
    describe(run1, "pair");
    const SyncUnit* u = run1.unit("pair");
    CHECK(u && u->applied && u->onsets > int(n.size() / 2));
    if (!u || !u->applied) return;
    const Residuals res = residuals(n, *u, nullptr, nullptr);
    print_residuals("pair", res);
    CHECK(res.median <= 1.5 && res.within3 >= 0.9);
}

void s18() {
    std::printf("S18: two ungrouped units that are mics of one source\n");
    const Scene sc = make_scene();
    Notes n = bassline(sc.beats, 18);
    jitter(n, 8.0, 30.0, 181);
    const auto x = render_notes(Material::burst, n, sc.seconds, 182);
    Renderer r;
    r.add("kit", sc.ref);
    r.add("close", x);
    r.add("room", mic(x, 3.0, -6.0, false));
    const Run run1 = run(r, with_reference(r, "kit"));
    describe(run1, "close");
    describe(run1, "room");
    for (const char* name : {"close", "room"}) {
        const SyncUnit* u = run1.unit(name);
        CHECK(u && u->reason.find("close and room look like the same source") != std::string::npos);
    }
}

void s19() {
    std::printf("S19: pad, poisson, three notes, silence, white noise: all left alone\n");
    const Scene sc = make_scene();
    Renderer r;
    r.add("kit", sc.ref);
    auto pad_x = silence(sc.seconds);
    pad(pad_x);
    r.add("pad", pad_x);
    auto pz = silence(sc.seconds);
    burst(pz, poisson(sc.seconds, 3.0, 191), 192);
    r.add("poisson", pz);
    Notes three = quarters(sc.beats);
    three.resize(3);
    r.add("three", render_notes(Material::burst, three, sc.seconds, 193));
    r.add("silence", silence(sc.seconds));
    auto wn = silence(sc.seconds);
    Rng g(194);
    for (float& s : wn) s = float(0.1 * g.symmetric());
    r.add("noise", wn);
    const Run run1 = run(r, with_reference(r, "kit"));
    CHECK(run1.ok);
    for (const char* name : {"pad", "poisson", "three", "silence", "noise"}) {
        describe(run1, name);
        const SyncUnit* u = run1.unit(name);
        CHECK(u && !u->applied && !u->reason.empty() && u->segments.empty());
        if (const UnitDiagnostics* d = run1.diag_of(name); d && d->stats.n_eff > 0.0)
            std::printf("      R_m %.3f, n %.1f\n", d->stats.rm, d->stats.n_eff);
    }
    // 6.3's rhythm test against its closed-form null (54fa0e7e2): a random
    // onset stream is refused on every seed.
    int refused = 0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        Renderer q;
        q.add("kit", sc.ref);
        auto x = silence(sc.seconds);
        burst(x, poisson(sc.seconds, 3.0, 1000 + seed), 2000 + seed);
        q.add("poisson", x);
        const Run rq = run(q, with_reference(q, "kit"));
        const SyncUnit* u = rq.unit("poisson");
        // Refused earlier (no match, whole-track offset) is refused too;
        // once it was matched, only the rhythm test may be the reason.
        const UnitDiagnostics* d = rq.diag_of("poisson");
        const bool tested = d && d->stats.n_eff > 0.0;
        const bool ok = u && !u->applied && (!tested || u->reason.find("rhythm") != std::string::npos);
        refused += ok;
        std::printf("    poisson seed %llu: %s, R_m %.3f, n %.1f\n", static_cast<unsigned long long>(seed),
                    u ? u->reason.c_str() : "?", tested ? d->stats.rm : 0.0, tested ? d->stats.n_eff : 0.0);
    }
    std::printf("    poisson refused on %d of 20 seeds\n", refused);
    CHECK(refused == 20);
}

}  // namespace

int main() {
    s16();
    s17();
    s18();
    s19();
    return finish("analyze_synctracks_groups");
}
