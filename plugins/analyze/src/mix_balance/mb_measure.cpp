// SPDX-License-Identifier: GPL-3.0-or-later
#include "mb_measure.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::mixbalance {

double db10(double power) { return 10.0 * std::log10(power > 1e-30 ? power : 1e-30); }

double percentile(std::vector<double> v, double p) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    const double pos = p * double(v.size() - 1);
    const std::size_t lo = static_cast<std::size_t>(std::floor(pos));
    const std::size_t hi = std::min(lo + 1, v.size() - 1);
    return v[lo] + (pos - double(lo)) * (v[hi] - v[lo]);
}

std::vector<char> gate_windows(const std::vector<double>& total) {
    double top = 0.0;
    for (double t : total) top = std::max(top, t);
    std::vector<char> use(total.size(), 0);
    for (std::size_t i = 0; i < total.size(); ++i) use[i] = top > 0.0 && total[i] >= top * kGateRel;
    return use;
}

MixBandSet spectrum_of(const std::vector<double>& e, const std::vector<char>& use) {
    MixBandSet out;
    std::array<double, kMixBands> mean{};
    std::size_t n = 0;
    for (std::size_t w = 0; w < use.size(); ++w) {
        if (!use[w]) continue;
        for (std::size_t b = 0; b < kMixBands; ++b) mean[b] += e[w * kMixBands + b];
        ++n;
    }
    double total = 0.0;
    for (double m : mean) total += m;
    if (n == 0 || !(total > 0.0)) return out;
    for (std::size_t b = 0; b < kMixBands; ++b) out.db[b] = db10(std::max(mean[b], total * kFloorRel) / total);
    out.valid = true;
    return out;
}

MixBandSet dynamics_of(const std::vector<double>& e, const std::vector<char>& use) {
    MixBandSet out;
    std::size_t n = 0;
    double total = 0.0;
    for (std::size_t w = 0; w < use.size(); ++w) {
        if (!use[w]) continue;
        ++n;
        for (std::size_t b = 0; b < kMixBands; ++b) total += e[w * kMixBands + b];
    }
    if (n < kMinWindows || !(total > 0.0)) return out;
    const double floor_e = kFloorRel * total / double(n);
    std::vector<double> level;
    level.reserve(n);
    for (std::size_t b = 0; b < kMixBands; ++b) {
        level.clear();
        for (std::size_t w = 0; w < use.size(); ++w)
            if (use[w]) level.push_back(db10(e[w * kMixBands + b] + floor_e));
        out.db[b] = percentile(level, 0.95) - percentile(level, 0.10);
    }
    out.valid = true;
    return out;
}

MixBandSet band_crest_of(const Spectrogram& s) {
    MixBandSet out;
    std::vector<double> total(s.total.begin(), s.total.end());
    const std::vector<char> use = gate_windows(total);
    std::array<double, kMixBands> peak{}, mean{};
    std::size_t n = 0;
    for (std::size_t t = 0; t < s.frames; ++t) {
        if (!use[t]) continue;
        ++n;
        for (std::size_t b = 0; b < kMixBands; ++b) {
            const double v = double(s.band8[t * kMixBands + b]);
            peak[b] = std::max(peak[b], v);
            mean[b] += v;
        }
    }
    if (n == 0) return out;
    for (std::size_t b = 0; b < kMixBands; ++b)
        out.db[b] = mean[b] > 0.0 ? db10(peak[b] / (mean[b] / double(n))) : 0.0;
    out.valid = true;
    return out;
}

LevelTable level_table(const Spectrogram& s) {
    LevelTable t;
    t.frames = s.frames;
    t.db.resize(s.erb.size());
    for (std::size_t i = 0; i < s.erb.size(); ++i)
        t.db[i] = static_cast<float>(10.0 * std::log10(std::max(double(s.erb[i]), 1e-20)));
    return t;
}

std::array<float, kMaskingBands> active_floor_db(const Spectrogram& bus) {
    std::array<float, kMaskingBands> floor_db{};
    for (int k = 0; k < kMaskingBands; ++k) {
        double top = 0.0;
        for (std::size_t t = 0; t < bus.frames; ++t) top = std::max(top, double(bus.erb[t * kMaskingBands + std::size_t(k)]));
        floor_db[std::size_t(k)] = static_cast<float>(std::max(db10(top * kMaskActiveRel), kMaskFloorMinDb));
    }
    return floor_db;
}

CellStats cell_stats(const LevelTable& a, const LevelTable& b, int k, float floor_db, float da, float db) {
    CellStats c;
    const std::size_t n = std::min(a.frames, b.frames);
    for (std::size_t t = 0; t < n; ++t) {
        const float la = a.db[t * kMaskingBands + std::size_t(k)] + da;
        const float lb = b.db[t * kMaskingBands + std::size_t(k)] + db;
        if (la < floor_db || lb < floor_db) continue;
        const double gap = double(la) - double(lb);
        ++c.both;
        c.gap_sum += gap;
        if (std::fabs(gap) < kMaskingWindowDb) {
            ++c.contested;
            c.inside += kMaskingWindowDb - std::fabs(gap);
        }
    }
    return c;
}

void masking_cells(const std::vector<std::string>& ids, const std::vector<Spectrogram>& tracks, const Spectrogram& bus,
                   std::vector<MaskingCell>& out) {
    out.clear();
    const auto floor_db = active_floor_db(bus);
    std::vector<LevelTable> tables;
    tables.reserve(tracks.size());
    for (const auto& s : tracks) tables.push_back(level_table(s));
    for (std::size_t a = 0; a < tracks.size(); ++a)
        for (std::size_t b = a + 1; b < tracks.size(); ++b)
            for (int k = 0; k < kMaskingBands; ++k) {
                const CellStats c = cell_stats(tables[a], tables[b], k, floor_db[std::size_t(k)], 0.0f, 0.0f);
                if (c.both < kMinCoActive || c.contested == 0) continue;
                const double fraction = double(c.contested) / double(c.both);
                if (fraction < kMinCellFraction) continue;
                const bool a_louder = c.gap_sum >= 0.0;
                MaskingCell cell;
                cell.masker = ids[a_louder ? a : b];
                cell.maskee = ids[a_louder ? b : a];
                cell.band = k;
                cell.contested_fraction = fraction;
                cell.contested_db = std::min(c.inside / double(c.contested), kMaskingWindowDb);
                out.push_back(std::move(cell));
            }
}

}  // namespace sonora::analyze::mixbalance
