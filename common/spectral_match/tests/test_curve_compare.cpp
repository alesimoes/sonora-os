// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Reference view's comparisons (ADR-0419): references averaged song by
// song, the level match, regions of excess and deficit, and who holds them.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/spectral_match/band_curve.h"

using namespace sonora::spectral_match;

namespace {

int g_fail = 0;
void check(bool ok, const std::string& what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what.c_str()), ++g_fail;
}

bool same(double a, double b) { return std::fabs(a - b) < 1e-9; }

Curve sloped(double level) {
    Curve c{};
    for (std::size_t i = 0; i < kCurvePoints; ++i) c[i] = level - 0.2 * double(i);
    return c;
}

Curve raised(Curve c, std::size_t first, std::size_t last, double db) {
    for (std::size_t i = first; i <= last; ++i) c[i] += db;
    return c;
}

void test_level_match() {
    const Curve reference = sloped(-20.0);
    // 6 dB louder and 4 dB of excess in a few points: the median ignores them.
    const Difference d = difference(raised(sloped(-14.0), 50, 54, 4.0), reference);
    check(same(d.matched_db, 6.0), "a gain offset is matched");
    check(same(d.db[52], 4.0) && same(d.db[10], 0.0) && same(d.db[100], 0.0), "and only it");

    const Curve db = curve_db(Curve{});
    check(db[0] == kCurveFloorDb, "no power reads the floor");
}

void test_references_weigh_the_same() {
    // The second song is 30 dB louder: it must not win.
    const Curve mean = average_references({raised(sloped(-40.0), 0, 5, 2.0), sloped(-10.0)});
    const Curve flat = average_references({sloped(0.0)});
    check(same(mean[3] - flat[3], 1.0) && same(mean[60], flat[60]), "each song has equal weight");
    check(average_references({}) == Curve{}, "none is flat");
}

void test_regions() {
    Curve d{};
    d[3] = 5.0;                       // one point: not a region
    d[10] = d[12] = 1.5;              // exactly the threshold counts
    d[11] = 3.4;
    d[13] = -2.0;                     // touching, but missing: another region
    d[14] = -4.0;
    d[40] = d[41] = 1.49;
    d[107] = d[108] = 2.0;            // up to the last point
    const std::vector<Region> r = find_regions(d);
    check(r.size() == 3, "three regions, got " + std::to_string(r.size()));
    if (r.size() != 3) return;
    check(r[0].first == 10 && r[0].last == 12 && r[0].peak == 11 && same(r[0].peak_db, 3.4), "the excess");
    check(r[1].first == 13 && r[1].last == 14 && r[1].peak == 14 && same(r[1].peak_db, -4.0), "the deficit");
    check(r[2].first == 107 && r[2].last == 108, "the last points");

    Curve many{};
    for (std::size_t k = 0; k < 10; ++k) many[10 * k] = many[10 * k + 1] = 2.0 + double(k);
    const std::vector<Region> top = find_regions(many);
    check(top.size() == kMaxRegions && top.front().first == 20 && top.back().first == 90,
          "the eight largest, in order of frequency");
}

Curve level(double power) {
    Curve c{};
    c.fill(power);
    return c;
}

void test_owners() {
    const Region region{20, 25, 22, 3.0};
    Owners o = region_owners(region, {level(1.0), level(6.2), level(2.8)});
    check(o.first == 1 && same(o.first_share, 0.62) && o.second == -1, "one source holds it");
    o = region_owners(region, {level(4.0), level(3.0), level(3.0)});
    check(o.first == 0 && o.second == -1, "40 % is enough");
    o = region_owners(region, {level(2.0), level(3.0), level(3.5), level(1.5)});
    check(o.first == 2 && o.second == 1 && same(o.first_share, 0.35) && same(o.second_share, 0.30),
          "under 40 % the two largest are named");
    // Only the region's own points count.
    Curve elsewhere{};
    elsewhere[60] = 1000.0;
    o = region_owners(region, {elsewhere, level(1.0)});
    check(o.first == 1 && same(o.first_share, 1.0), "power elsewhere names nobody");
    o = region_owners(region, {Curve{}, Curve{}});
    check(o.first == -1 && o.second == -1, "silence names nobody");
    check(region_owners(region, {}).first == -1, "no source");
}

void test_shares() {
    Curve a = level(1.0), b = level(3.0);
    a[7] = b[7] = 0.0;
    const std::vector<Curve> s = shares({a, b});
    check(same(s[0][50], 0.25) && same(s[1][50], 0.75), "shares of the sum");
    check(s[0][7] == 0.0 && s[1][7] == 0.0, "silence has no shares");
    const std::vector<std::size_t> top = largest_sources(shares({level(1), level(5), level(3), level(5)}), 3);
    check(top == std::vector<std::size_t>({1, 3, 2}), "largest first, ties in order");
    check(largest_sources({}, 5).empty(), "none");
}

}  // namespace

int main() {
    test_level_match();
    test_references_weigh_the_same();
    test_regions();
    test_owners();
    test_shares();
    if (g_fail != 0) return 1;
    std::puts("curve compare: ok");
    return 0;
}
