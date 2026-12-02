// SPDX-License-Identifier: GPL-3.0-or-later
//
// The live rule's drum scan and level 2 (owner, lvl2; live_kit.h,
// live_level2.h) on synthetic onsets: kit membership by name and by sound
// (sparse tom mics in the kit, guitars out), the per-piece diagnostic, the
// subdivision targets taken from the kit's real hits, the ambiguity guard
// and the head's priority, and the local lag curve following a drifting
// lag.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "synctracks/live_kit.h"
#include "synctracks/live_level2.h"

using namespace sonora::analyze::synctracks;

namespace {

int failures = 0;

#define CHECK(c)                                                          \
    do {                                                                  \
        if (!(c)) {                                                       \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

constexpr double kRate = 48000.0;
constexpr double kBeat = 24000.0;  // 120 bpm

Onset onset(double at, float strength = 0.8f) {
    Onset o;
    o.peak = o.start = o.end = at;
    o.strength = strength;
    o.sigma = 10.0f;
    o.transient = true;
    return o;
}

std::vector<double> beats(int n) {
    std::vector<double> b;
    for (int k = 0; k < n; ++k) b.push_back(kBeat * (k + 1));
    return b;
}

void test_names() {
    DrumPiece p = DrumPiece::other;
    CHECK(drum_piece_from_name("BMB", p) && p == DrumPiece::kick);
    CHECK(drum_piece_from_name("BMB.dup1", p) && p == DrumPiece::kick);
    CHECK(drum_piece_from_name("CXVerb", p) && p == DrumPiece::snare);
    CHECK(drum_piece_from_name("CX.dup2", p) && p == DrumPiece::snare);
    CHECK(drum_piece_from_name("T2", p) && p == DrumPiece::tom);
    CHECK(drum_piece_from_name("T3", p) && p == DrumPiece::tom);
    CHECK(drum_piece_from_name("CH", p) && p == DrumPiece::hat);
    CHECK(drum_piece_from_name("OVERS", p) && p == DrumPiece::overhead);
    CHECK(drum_piece_from_name("Kick In", p) && p == DrumPiece::kick);
    CHECK(!drum_piece_from_name("Baixo", p));
    CHECK(!drum_piece_from_name("Chorus Gtr", p));
    CHECK(!drum_piece_from_name("Teclado", p));
}

// Backbone: a kick on every beat. A sparse tom mic named T2 (a hit every
// fourth bar), an unnamed percussion whose hits are the kit's own, and a
// guitar on the beats with a low transient share.
void test_membership() {
    std::vector<UnitFeatures> f(4);
    std::vector<Target> kit;
    for (double b : beats(64)) {
        f[0].onsets.push_back(onset(b));
        kit.push_back({b, 0.8f});
        f[2].onsets.push_back(onset(b + 100.0));
        f[3].onsets.push_back(onset(b + 300.0));
    }
    for (int k = 0; k < 64; k += 16) f[1].onsets.push_back(onset(kBeat * (k + 1.5)));
    f[0].perc = 0.9;
    f[1].perc = 0.5;
    f[2].perc = 0.8;
    f[3].perc = 0.1;
    const std::vector<std::string> names = {"BMB", "T2", "Perc", "Gtr Base"};
    const std::vector<std::size_t> m = live_kit_members(f, names, {0}, kit, kRate);
    CHECK(m.size() == 3 && m[0] == 0 && m[1] == 1 && m[2] == 2);
}

// The kick sits on the line; the snare 20 ms late on half its hits: the
// diagnostic says which drum is broken.
void test_diagnostic() {
    std::vector<UnitFeatures> f(2);
    std::vector<Target> heads;
    const std::vector<double> b = beats(64);
    for (std::size_t k = 0; k < b.size(); ++k) {
        f[0].onsets.push_back(onset(b[k]));
        heads.push_back({b[k], 1.0f});
        if (k % 2) f[1].onsets.push_back(onset(b[k] + (k % 4 == 1 ? 960.0 : 0.0)));
    }
    const DrumScan s = drum_scan(f, {"BMB", "CX"}, {0, 1}, heads, b, 120.0, 4, kRate);
    CHECK(s.ran && s.pieces.size() == 2 && !s.windows.empty());
    if (s.pieces.size() != 2) return;
    CHECK(s.pieces[0].piece == DrumPiece::kick && s.pieces[0].beyond5 == 0 && std::fabs(s.pieces[0].median_ms) < 1.0);
    CHECK(s.pieces[1].piece == DrumPiece::snare && s.pieces[1].beyond15 == 16 && s.pieces[1].beyond30 == 0);
    for (const DrumScanWindow& w : s.windows) CHECK(std::fabs(w.bpm - 120.0) < 0.5);
    CHECK(drum_scan_lines(s).size() == 4);
    CHECK(drum_scan_brief(s).find("loosest CX") != std::string::npos);
}

// Hats on the eighths 6 ms early and a ghost snare on the last sixteenth:
// those hits are the targets, not the grid points; nothing at the empty
// sixteenths.
void test_subdivisions() {
    std::vector<Target> kit, heads;
    const std::vector<double> b = beats(16);
    for (double x : b) {
        kit.push_back({x, 1.0f});
        heads.push_back({x, 1.0f});
        kit.push_back({x + 0.5 * kBeat - 288.0, 0.4f});
        kit.push_back({x + 0.75 * kBeat + 150.0, 0.2f});
    }
    std::sort(kit.begin(), kit.end(), [](const Target& a, const Target& c) { return a.at < c.at; });
    const std::vector<Target> subs = subdivision_targets(kit, heads, b, 0.08 * kRate, kRate);
    CHECK(subs.size() == 2 * (b.size() - 1));
    for (const Target& t : subs) {
        CHECK(t.sub);
        const double frac = std::fmod(t.at - kBeat, kBeat);
        CHECK(std::fabs(frac - (0.5 * kBeat - 288.0)) < 1.0 || std::fabs(frac - (0.75 * kBeat + 150.0)) < 1.0);
    }
}

// Head at 2 beats, a subdivision 6000 frames later (w = 2700): a note 500
// after the head is the head's; one 2000 after it lies within 20 % of the
// midpoint and is not moved; a note 200 before the subdivision is its.
void test_ambiguity_and_priority() {
    std::vector<Target> t = {{2 * kBeat, 1.0f}, {2 * kBeat + 6000.0, 0.5f, true}, {3 * kBeat, 1.0f}};
    std::vector<Onset> on = {onset(2 * kBeat + 500.0), onset(2 * kBeat + 5800.0), onset(3 * kBeat + 2000.0)};
    std::vector<Match> m;
    Level2Counts c;
    const double cover = level2_matches(on, t, 0.08 * kRate, kBeat, LagCurve{}, 0.0, m, c);
    CHECK(m.size() == 3);
    CHECK(c.active == 2 && c.matched == 2 && cover == 1.0);
    CHECK(c.sub_active == 1 && c.sub_matched == 1 && c.ambiguous == 0);
    on[0] = onset(2 * kBeat + 2000.0);
    level2_matches(on, t, 0.08 * kRate, kBeat, LagCurve{}, 0.0, m, c);
    CHECK(c.ambiguous == 1);
    for (const Match& x : m) CHECK(x.onset != 0);
}

// The unit's lag drifts from 0 to +40 ms halfway: the curve follows it,
// and the windows centred by it find every note where a constant lag of
// 20 ms would leave the notes 20 ms off.
void test_local_lag() {
    const std::vector<double> b = beats(96);
    std::vector<Target> heads;
    std::vector<Onset> own;
    for (std::size_t k = 0; k < b.size(); ++k) {
        heads.push_back({b[k], 1.0f});
        own.push_back(onset(b[k] + (k < 48 ? 0.0 : 1920.0)));
    }
    const LagCurve c = local_lag_curve(own, heads, b, 4, 0.08 * kRate, kRate);
    CHECK(c.windows >= 10 && c.at.size() >= 8);
    CHECK(std::fabs(c.lag_at(b[8], 0.0)) < 100.0);
    CHECK(std::fabs(c.lag_at(b[90], 0.0) - 1920.0) < 100.0);
}

}  // namespace

int main() {
    test_names();
    test_membership();
    test_diagnostic();
    test_subdivisions();
    test_ambiguity_and_priority();
    test_local_lag();
    if (failures) std::fprintf(stderr, "%d check(s) failed\n", failures);
    else std::printf("ok\n");
    return failures ? 1 : 0;
}
