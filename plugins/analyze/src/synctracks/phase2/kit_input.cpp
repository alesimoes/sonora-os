// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/kit_input.h"

#include <algorithm>
#include <cmath>

#include "synctracks/sync_pipeline.h"

namespace sonora::analyze::synctracks {

namespace {

bool backbone(const phase2::DrumHit& h) {
    return !h.secondary && (h.role == phase2::DrumRole::kick || h.role == phase2::DrumRole::snare);
}

// The pooled onset nearest `t`, within `tol` frames; onsets.size() if none.
std::size_t nearest_onset(const std::vector<Onset>& on, double t, double tol) {
    std::size_t best = on.size();
    double bd = tol;
    for (std::size_t i = 0; i < on.size(); ++i) {
        const double d = std::fabs(on[i].peak - t);
        if (d <= bd) bd = d, best = i;
    }
    return best;
}

std::size_t nearest_hit(const std::vector<KitHit>& hits, double t) {
    std::size_t best = hits.size();
    double bd = 1e300;
    for (std::size_t i = 0; i < hits.size(); ++i) {
        const double d = std::fabs(hits[i].at - t);
        if (d < bd) bd = d, best = i;
    }
    return best;
}

KitHit kit_hit(const phase2::DrumAnalysis& a, const phase2::DrumHit& h, std::size_t onset) {
    KitHit k;
    k.onset = onset;
    k.role = h.role == phase2::DrumRole::kick ? KitRole::kick : KitRole::snare;
    k.at = h.t;
    k.ghost = h.ghost;
    const double kq = std::round(4.0 * a.grid.position(h.t)) / 4.0;
    k.grid = a.grid.at(kq);
    k.spacing = std::fabs(a.grid.at(kq + 0.25) - k.grid);
    k.window = a.grid.window_of(kq);
    return k;
}

// The kit's tracks as the analysis wants them: one mono per track. A unit
// renders one buffer per member; a stereo track gives two, summed here.
std::vector<phase2::DrumTrackInput> track_inputs(const UnitSpec& kit, const Members& mics) {
    std::vector<phase2::DrumTrackInput> out;
    const std::size_t n = kit.track_ids.size();
    if (n == 0 || mics.empty()) return out;
    const std::size_t per = mics.size() % n == 0 ? mics.size() / n : 0;
    for (std::size_t t = 0; t < n; ++t) {
        phase2::DrumTrackInput in;
        in.id = kit.track_ids[t];
        in.name = kit.name;
        const std::size_t lo = per ? t * per : 0, hi = per ? lo + per : mics.size();
        for (std::size_t m = lo; m < hi; ++m) {
            if (in.audio.size() < mics[m].size()) in.audio.resize(mics[m].size(), 0.0f);
            for (std::size_t i = 0; i < mics[m].size(); ++i) in.audio[i] += mics[m][i];
        }
        out.push_back(std::move(in));
        if (!per) break;  // members not per track: one pooled input
    }
    return out;
}

}  // namespace

KitInput kit_input_from(const phase2::DrumAnalysis& a, const std::vector<Onset>& onsets, double rate) {
    KitInput in;
    in.onsets = onsets;
    in.confirmed = a.kit_confirmed;
    in.members_wanted = a.kit_members;
    if (a.grid.empty()) return in;
    const double tol = 0.010 * rate;
    for (const phase2::DrumHit& h : a.hits) {
        if (!backbone(h)) continue;
        const std::size_t o = nearest_onset(onsets, h.t, tol);
        if (o < onsets.size()) in.hits.push_back(kit_hit(a, h, o));
    }
    std::stable_sort(in.hits.begin(), in.hits.end(), [](const KitHit& x, const KitHit& y) { return x.at < y.at; });
    for (const phase2::TempoWindow& w : a.windows) {
        KitWindow k;
        k.scatter = a.scatter;
        k.usable = w.usable;
        in.windows.push_back(k);
    }
    for (const phase2::RunOver& r : a.runovers) {
        KitRunOver k;
        k.first = nearest_hit(in.hits, r.t1);
        k.second = nearest_hit(in.hits, r.t2);
        if (k.first >= in.hits.size() || k.second >= in.hits.size() || k.first == k.second) continue;
        if (k.first > k.second) std::swap(k.first, k.second);
        k.kind = phase2::runover_kind_name(r.kind);
        k.on_body = r.on_body;
        k.bar = r.bar;
        k.beat = int(std::floor(r.beat));
        in.runovers.push_back(k);
    }
    return in;
}

KitAnalysis drum_kit_analysis(std::shared_ptr<const SyncSettings> sync, phase2::Phase2Settings settings,
                              std::shared_ptr<phase2::DrumAnalysis> keep) {
    return [sync, settings, keep](const UnitSpec& kit, const Members& mics, const std::vector<Onset>& onsets,
                                  KitInput& in, std::string& error) {
        phase2::DrumAnalysis a = phase2::analyze_drums(track_inputs(kit, mics), *sync, settings, {}, nullptr);
        if (!a.ran || a.grid.empty()) {
            error = a.warnings.empty() ? "drums not aligned: no drum grid" : "drums not aligned: " + a.warnings.front();
            if (keep) *keep = std::move(a);
            return false;
        }
        in = kit_input_from(a, onsets, settings.rate);
        if (keep) *keep = std::move(a);
        return true;
    };
}

}  // namespace sonora::analyze::synctracks
