// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_reference.h"

#include <algorithm>
#include <cstdio>

#include "tone_isolate.h"

namespace sonora::analyze::guitar_rebuild {

bool isolate_reference(const StereoBuffer& region, IsolateMode mode, StereoBuffer& isolated, std::string& error) {
    MonoBuffer a, b, ia, ib;
    a.sample_rate = b.sample_rate = region.rate;
    a.samples = region.l;
    b.samples = region.r;
    if (!tonematch::isolate_guitar(a, mode, ia, error) || !tonematch::isolate_guitar(b, mode, ib, error)) return false;
    isolated.rate = region.rate;
    isolated.l = std::move(ia.samples);
    isolated.r = std::move(ib.samples);
    return true;
}

StereoBuffer weight_toward_side(const StereoBuffer& in) {
    StereoBuffer out;
    out.rate = in.rate;
    out.l.resize(in.frames());
    out.r.resize(in.frames());
    for (std::size_t i = 0; i < in.frames(); ++i) {
        const double m = 0.5 * (double(in.l[i]) + in.r[i]), s = 0.5 * (double(in.l[i]) - in.r[i]);
        out.l[i] = static_cast<float>(kRefMidWeight * m + kRefSideWeight * s);
        out.r[i] = static_cast<float>(kRefMidWeight * m - kRefSideWeight * s);
    }
    return out;
}

bool measure_reference(const StereoBuffer& isolated, SignalMeasure& out, std::string& error) {
    SignalMeasure plain;
    if (!measure_signal(isolated, plain, error)) return false;
    if (!measure_signal(weight_toward_side(isolated), out, error)) return false;
    out.m.side_db = plain.m.side_db;
    return true;
}

api::RebuildMeasure target_from_reference(const SignalMeasure& reference, const SignalMeasure& current,
                                          std::vector<std::string>& notes) {
    api::RebuildMeasure t = reference.m;
    const double lim = api::kMaxRebuildTargetDb - 1e-6;  // the decoder refuses 6.0000000001
    for (std::size_t r = 0; r < api::kRebuildRegionCount; ++r) {
        const auto region = static_cast<api::RebuildRegion>(r);
        const double own = current.m.band_db[r];
        if (region == api::RebuildRegion::Low) {
            t.band_db[r] = own;
            continue;
        }
        const double c = std::min(own + lim, std::max(own - lim, t.band_db[r]));
        if (c != t.band_db[r] && notes.size() < api::kMaxRebuildNotes) {
            char buf[160];
            std::snprintf(buf, sizeof buf, "%s target limited to %+.1f dB of the guitar (the reference asks %+.1f dB)",
                          api::rebuild_region_name(region), c - own, t.band_db[r] - own);
            notes.push_back(buf);
        }
        t.band_db[r] = c;
    }
    return t;
}

}  // namespace sonora::analyze::guitar_rebuild
