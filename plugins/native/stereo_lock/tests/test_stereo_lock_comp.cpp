// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock's per-band mid/side compressor (ADR-0388): the static curve,
// one part never moving the other, the linked pair, switching while playing,
// and no heap call.
#include <cmath>

#include "band_compressor.h"
#include "fixture.h"
#include "sonora/native/stereo_lock.h"

namespace sl_test {

namespace {

using namespace sonora::native;
using namespace sonora::native::stereo_lock;

constexpr double kFs = 48000.0;
constexpr std::uint32_t kBlock = 32;

CompSettings settings(bool mid, bool side, double ratio) {
    const auto coef = [](double ms) { return 1.0 - std::exp(-static_cast<double>(kBlock) / (ms * 1e-3 * kFs)); };
    CompSettings s;
    s.mid = mid;
    s.side = side;
    s.threshold_db = -24.0;
    s.ratio = ratio;
    s.ballistics = Ballistics{coef(20.0), coef(200.0)};
    return s;
}

// A steady mid tone at `dbfs` peak through one band: the reduction at the end.
double reduction(double hz, double dbfs, double ratio) {
    BandCompressor c;
    c.prepare(kFs);
    const CompSettings s = settings(true, false, ratio);
    const double a = std::pow(10.0, dbfs / 20.0);
    for (std::size_t pos = 0; pos < static_cast<std::size_t>(2.0 * kFs); pos += kBlock) {
        c.update(s, kBlock);
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            const double x = a * std::sin(2.0 * kPi * hz * static_cast<double>(pos + i) / kFs);
            double dl = 0.0, dr = 0.0;
            c.apply(i, x, x, dl, dr);
        }
    }
    CHECK(c.side_reduction_db() == 0.0, "the side is not compressed");
    return c.mid_reduction_db();
}

void test_static_curve() {
    for (double ratio : {2.0, 4.0})
        for (double hz : {60.0, 1000.0, 9000.0})
            for (double level : {-40.0, -18.0, -12.0, -6.0}) {
                const double over = level + 24.0;
                const double want = over > 3.0 ? over * (1.0 - 1.0 / ratio) : 0.0;
                const double got = reduction(hz, level, ratio);
                CHECK(std::fabs(got - want) <= 0.5, "%.0f:1, %.0f Hz at %.0f dBFS: %.2f dB, want %.2f", ratio, hz, level,
                      got, want);
            }
}

Settings only_band3(Compress mode) {
    Settings s;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        s.push_back({band_param(b, kFieldBalance), 0.0f});
        s.push_back({band_param(b, kFieldAmount), 0.0f});
    }
    s.push_back({band_v2_param(2, kFieldComp), static_cast<float>(mode)});
    s.push_back({band_v2_param(2, kFieldCompThreshold), -40.0f});
    s.push_back({band_v2_param(2, kFieldCompRatio), 4.0f});
    return s;
}

// Mid at 1 kHz, side at 700 Hz unless said, both in band 3 (400 Hz - 2 kHz).
Stereo two_tones(double seconds, double side_hz = 700.0) {
    const auto n = static_cast<std::size_t>(seconds * kFs);
    std::vector<double> l(n), r(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / kFs;
        const double m = 0.2 * std::sin(2.0 * kPi * 1000.0 * t), s = 0.1 * std::sin(2.0 * kPi * side_hz * t);
        l[i] = m + s;
        r[i] = m - s;
    }
    return to_stereo(l, r);
}

struct Parts {
    double mid = 0.0, side = 0.0;  // rms over the last second
};
Parts parts(const Stereo& x) {
    Parts p;
    const auto from = x.size() - static_cast<std::size_t>(kFs);
    for (std::size_t i = from; i < x.size(); ++i) {
        const double m = 0.5 * (double(x.l[i]) + x.r[i]), s = 0.5 * (double(x.l[i]) - x.r[i]);
        p.mid += m * m;
        p.side += s * s;
    }
    return p;
}

void test_parts_are_apart() {
    const Stereo in = two_tones(3.0);
    auto off = make(only_band3(kCompressOff), kFs);
    const Parts dry = parts(render(*off, in));
    auto mid = make(only_band3(kCompressMid), kFs);
    auto side = make(only_band3(kCompressSide), kFs);
    auto both = make(only_band3(kCompressBoth), kFs);
    const Parts m = parts(render(*mid, in)), s = parts(render(*side, in));
    // One frequency for the pair: the band is not flat to its edges, so one
    // gain still moves two frequencies by two amounts.
    const Stereo same = two_tones(3.0, 1000.0);
    auto off_same = make(only_band3(kCompressOff), kFs);
    const Parts dry_same = parts(render(*off_same, same)), b = parts(render(*both, same));
    std::printf("  mid only: M %.2f S %.2f; side only: M %.2f S %.2f; both: M %.2f S %.2f dB\n", db(m.mid / dry.mid),
                db(m.side / dry.side), db(s.mid / dry.mid), db(s.side / dry.side), db(b.mid / dry_same.mid),
                db(b.side / dry_same.side));
    CHECK(db(m.mid / dry.mid) < -6.0 && std::fabs(db(m.side / dry.side)) <= 0.02, "Mid: the side stays");
    CHECK(db(s.side / dry.side) < -6.0 && std::fabs(db(s.mid / dry.mid)) <= 0.02, "Side: the mid stays");
    CHECK(std::fabs(db(b.mid / dry_same.mid) - db(b.side / dry_same.side)) <= 0.1 && db(b.mid / dry_same.mid) < -6.0,
          "Both: one gain, so the image holds");
}

void test_switch_while_playing() {
    const Stereo in = two_tones(2.0);
    std::vector<Ev> ev;
    for (std::uint64_t k = 0; k < 12; ++k)
        ev.push_back({20011 + 5003 * k, band_v2_param(2, kFieldComp), static_cast<float>(k % kCompressCount)});
    auto p = make(only_band3(kCompressOff), kFs);
    long allocations = 0;
    const Stereo out = render(*p, in, ev, 100, &allocations);
    CHECK(allocations == 0, "no heap call in process(): %ld", allocations);
    CHECK(all_finite_normal(out), "finite, no subnormal");
    double worst_in = 0.0, worst_out = 0.0;
    for (std::size_t i = 9601; i < in.size(); ++i) {
        worst_in = std::fmax(worst_in, std::fabs(double(in.l[i]) - in.l[i - 1]));
        worst_out = std::fmax(worst_out, std::fabs(double(out.l[i]) - out.l[i - 1]));
    }
    CHECK(worst_out <= 1.5 * worst_in, "no step: %.4f against the signal's own %.4f", worst_out, worst_in);
}

}  // namespace

void compress_tests() {
    test_static_curve();
    test_parts_are_apart();
    test_switch_while_playing();
}

}  // namespace sl_test
