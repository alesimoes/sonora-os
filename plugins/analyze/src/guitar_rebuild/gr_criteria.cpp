// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_criteria.h"

#include <cmath>
#include <cstdio>

namespace sonora::analyze::guitar_rebuild {
namespace {

void fail(CriteriaResult& r, const char* fmt, const char* name, double a) {
    char buf[200];
    std::snprintf(buf, sizeof buf, fmt, name, a);
    r.failures.push_back(buf);
    r.met = false;
}

}  // namespace

CriteriaResult evaluate_criteria(const api::RebuildMeasure& t, const SignalMeasure& before, const SignalMeasure& after) {
    CriteriaResult r;
    for (std::size_t i = 0; i < api::kRebuildRegionCount; ++i) {
        const auto region = static_cast<api::RebuildRegion>(i);
        const double d = after.m.band_db[i] - t.band_db[i];
        if (region == api::RebuildRegion::Fizz) {
            if (d > kFizzOverDb) fail(r, "%s cannot stay under its target: %+.1f dB over", "fizz", d);
        } else if (std::fabs(d) > kBandTolDb) {
            fail(r, "%s cannot reach target: %+.1f dB off", api::rebuild_region_name(region), d);
        }
    }
    if (after.m.mud_index_db > t.mud_index_db + kIndexOverDb)
        fail(r, "%s index stays %.1f dB over the reference", "mud", after.m.mud_index_db - t.mud_index_db);
    if (after.m.harsh_index_db > t.harsh_index_db + kIndexOverDb)
        fail(r, "%s index stays %.1f dB over the reference", "harsh", after.m.harsh_index_db - t.harsh_index_db);
    for (std::size_t i = 0; i < after.prominence_db.size() && i < before.prominence_db.size(); ++i)
        if (after.prominence_db[i] > kResonanceLimitDb && before.prominence_db[i] <= kResonanceLimitDb) {
            fail(r, "a new %s resonance rises %.1f dB over the smoothed curve", "2-5 kHz", after.prominence_db[i]);
            break;
        }
    const double dl = after.lufs - before.lufs;
    if (std::fabs(dl) > kLoudnessTolLu) fail(r, "%s changes by %+.1f LU", "loudness", dl);
    if (after.low_mono_correlation < kLowMonoMin)
        fail(r, "%s below 300 Hz is %.2f (needs 0.8)", "mono correlation", after.low_mono_correlation);
    return r;
}

CriteriaResult evaluate_fine(const FineEq& fine) {
    CriteriaResult r;
    if (fine.max_smoothed_db > kFineTolDb) {
        char buf[200];
        std::snprintf(buf, sizeof buf, "fine detail near %.0f Hz stays %.1f dB off the target (limit %.1f dB)", fine.worst_hz,
                      fine.max_smoothed_db, kFineTolDb);
        r.failures.push_back(buf);
        r.met = false;
    }
    return r;
}

}  // namespace sonora::analyze::guitar_rebuild
