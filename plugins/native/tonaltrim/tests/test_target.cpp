// SPDX-License-Identifier: GPL-3.0-or-later
// Target sources (slice C): every source ends as a zero-mean 24-band shape.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include "check.h"
#include "sonora/tonaltrim/bands.h"
#include "sonora/tonaltrim/target.h"

using namespace sonora::tonaltrim;

namespace {

double mean_of(const TargetShape& s) {
    double m = 0;
    for (double x : s.db) m += x;
    return m / kBands;
}

// A 27-band diagnosis whose "measured minus deviation" is a +4 dB step below
// 1 kHz and -2 dB above; bands from `nulls_from` up are unmeasurable.
std::string diagnosis(int nulls_from) {
    std::string lvl = "[", dev = "[";
    const auto& g = master_band_centres();
    for (std::size_t i = 0; i < kMasterBands; ++i) {
        const bool null = static_cast<int>(i) >= nulls_from;
        const double t = g[i] < 1000 ? 4.0 : -2.0;
        lvl += (i ? ", " : "") + (null ? std::string("null") : std::to_string(-20.0 + t + 1.5));
        dev += (i ? ", " : "") + (null ? std::string("null") : std::to_string(1.5));
    }
    return "{\"band_db\": " + lvl + "], \"deviation_db\": " + dev + "]}";
}

std::string report(int nulls_from, bool after_ok) {
    const std::string d = diagnosis(nulls_from);
    return std::string("{\"schema\": 1, \"before\": ") + d + ", \"after\": " + (after_ok ? d : "{}") + "}";
}

}  // namespace

int main() {
    TargetShape s;
    std::string err;

    CHECK(neutral_target().db[5] == 0.0);
    for (const auto& f : factory_targets()) {
        CHECK(factory_target(f.id, s));
        CHECK(std::fabs(mean_of(s)) < 1e-9);
    }
    TargetShape warm, open;
    CHECK(factory_target("warm", warm) && factory_target("open", open));
    CHECK(warm.db[0] > warm.db[kBands - 1]);
    CHECK(open.db[0] < open.db[kBands - 1]);
    CHECK(!factory_target("nope", s));

    // A straight line in log f is a tilt: interpolation is exact there.
    std::vector<double> hz, db;
    for (double f = 31.25; f <= 16000; f *= 2) {
        hz.push_back(f);
        db.push_back(2.0 * std::log2(f / 1000.0));
    }
    CHECK(target_from_points(hz, db, s, err));
    CHECK(std::fabs(mean_of(s)) < 1e-9);
    const auto c = band_centres();
    CHECK_LE(std::fabs((s.db[20] - s.db[10]) - 2.0 * std::log2(c[20] / c[10])), 1e-6, "tilt slope error");

    // A measured spectrum is the level per bin: pink noise, which falls
    // 10 log10(f) there, is the flat shape, and white noise rises 3 dB per
    // octave over it. 1200 points over 80 Hz .. 6 kHz: the Match file that the
    // adaptive reader used to refuse for its size (audit 2026-12-27).
    {
        std::vector<double> fz, pink_db, white_db;
        for (int i = 0; i < 1200; ++i) {
            fz.push_back(80.0 * std::pow(75.0, i / 1199.0));
            pink_db.push_back(-10.0 * std::log10(fz.back() / 1000.0) - 37.0);
            white_db.push_back(-37.0);
        }
        TargetShape pk, wh;
        CHECK(target_from_spectrum(fz, pink_db, {}, pk, err));
        CHECK(target_from_spectrum(fz, white_db, {}, wh, err));
        double pink_spread = 0.0;
        for (std::size_t b = 0; b < kBands; ++b) pink_spread = std::max(pink_spread, std::fabs(pk.db[b]));
        CHECK_LE(pink_spread, 0.25, "pink noise as a measured spectrum against the flat shape, dB");
        std::size_t lo = 0, hi = 0;
        for (std::size_t b = 0; b < kBands; ++b) {
            if (c[b] < 250.0) lo = b + 1;
            if (c[b] < 2500.0) hi = b + 1;
        }
        CHECK_LE(std::fabs((wh.db[hi] - wh.db[lo]) - 10.0 * std::log10(c[hi] / c[lo])), 0.25,
                 "white noise as a measured spectrum against 3 dB per octave, dB");
        // The same points as a file, with and without the weight array.
        std::string text = "{\"bands_hz\":[";
        for (std::size_t i = 0; i < fz.size(); ++i) text += (i ? "," : "") + std::to_string(fz[i]);
        std::string tail = "],\"db\":[";
        for (std::size_t i = 0; i < fz.size(); ++i) tail += (i ? "," : "") + std::to_string(white_db[i]);
        std::string ones = "],\"weight\":[";
        for (std::size_t i = 0; i < fz.size(); ++i) ones += i ? ",1" : "1";
        TargetShape from_file;
        CHECK(parse_target_json(text + tail + "]}", from_file, err));
        CHECK_LE(std::fabs(from_file.db[hi] - wh.db[hi]), 0.01, "the 1200-point file against its points, dB");
        CHECK(parse_target_json(text + tail + ones + "]}", from_file, err));
        CHECK_LE(std::fabs(from_file.db[hi] - wh.db[hi]), 0.01, "the weighted 1200-point file against its points, dB");
    }

    // Bad input is refused with a message and leaves the output untouched.
    const TargetShape keep = s;
    const std::vector<double> z8(8, 0.0);
    CHECK(!target_from_points({100, 100, 200, 300, 400, 500, 600, 700}, z8, s, err));
    CHECK(!target_from_points({1, 2}, {0, 0}, s, err));
    CHECK(!target_from_points({-1, 2, 3, 4, 5, 6, 7, 8}, z8, s, err));
    CHECK(!target_from_points({1, 2, 3, 4, 5, 6, 7, 8}, {0, 0, 0, 0, 0, 0, 0, NAN}, s, err));
    CHECK(s.db == keep.db && !err.empty());
    // A wild level is clamped, never propagated.
    db.assign(hz.size(), 0.0);
    db[3] = 1000.0;
    CHECK(target_from_points(hz, db, s, err));
    for (double x : s.db) CHECK(std::fabs(x) <= kTargetLimitDb);

    // JSON round trip (the SDK file slot) and strictness.
    std::string text;
    CHECK(target_to_json(warm, text, err));
    TargetShape back;
    CHECK(parse_target_json(text, back, err));
    for (std::uint32_t b = 0; b < kBands; ++b) CHECK(std::fabs(back.db[b] - warm.db[b]) < 1e-3);
    CHECK(!parse_target_json("{\"bands_hz\": [1,2,3,4,5,6,7,8], \"db\": [0,0,0,0,0,0,0,0], \"x\": 1}", s, err));
    CHECK(!parse_target_json("[1,2]", s, err));
    CHECK(!parse_target_json("{\"bands_hz\": [", s, err));
    CHECK(!parse_target_json("{\"bands_hz\": [1,2,3,4,5,6,7,8], \"db\": [0,0,0,0,0,0,0,null]}", s, err));

    // Master report: the step is recovered, low side above the high side.
    CHECK(target_from_master_report(report(27, true), s, err));
    CHECK(std::fabs(mean_of(s)) < 1e-9);
    CHECK(s.db[0] > s.db[kBands - 1] + 3.0);
    // "after" unusable falls back to "before"; too few valid bands is refused.
    CHECK(target_from_master_report(report(27, false), s, err));
    CHECK(!target_from_master_report(report(10, true), s, err));
    CHECK(err.find("16 valid") != std::string::npos);
    CHECK(!target_from_master_report("{\"schema\": 1}", s, err));

    // Reference spectrum (ADR-0072 tone report): nulls skipped, short refused.
    std::string h = "[", r = "[", r2 = "[";
    const auto& g = master_band_centres();
    for (std::size_t i = 0; i < kMasterBands; ++i) {
        h += (i ? ", " : "") + std::to_string(g[i]);
        r += (i ? ", " : "") + (i < 3 ? std::string("null") : std::to_string(-1.0 * std::log2(g[i] / 1000.0)));
        r2 += (i ? ", " : "") + std::string(i < 20 ? "null" : "0");
    }
    CHECK(target_from_reference_spectrum("{\"pass\": \"tone\", \"bands_hz\": " + h + "], \"reference_db\": " + r + "]}",
                                         s, err));
    CHECK(s.db[2] > s.db[20]);
    CHECK(!target_from_reference_spectrum("{\"bands_hz\": " + h + "], \"reference_db\": " + r2 + "]}", s, err));
    CHECK(!target_from_reference_spectrum("{\"bands_hz\": [1,2], \"reference_db\": [0]}", s, err));
    return 0;
}
