// SPDX-License-Identifier: GPL-3.0-or-later
#include "measure_core.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::measure::detail {

namespace {

constexpr double kPowerFloor = 1e-30;
constexpr double kGainLimitDb = 60.0;

double db_of(double power) { return 10.0 * std::log10(std::max(power, kPowerFloor)); }

std::array<double, kToneBandCount> tone_power(const SpectrumStats& s) {
    std::array<double, kToneBandCount> p{};
    for (int i = 0; i < kGridBands; ++i) {
        const double c = grid_center_hz(i);
        for (std::size_t b = 0; b < kToneBandCount; ++b)
            if (c >= kToneBands[b].lo_hz && c < kToneBands[b].hi_hz) p[b] += s.band_power[i];
    }
    return p;
}

}  // namespace

bool analyze(const MeasureRequest& request, Analysis& out, std::string& error) {
    Analysis a;
    if (!prepare_signal(request, a.signal, error)) return false;
    if (!compute_stats(a.signal, a.stats, error)) return false;
    if (!compute_spectrum(a.signal, a.spectrum, error)) return false;
    if (a.spectrum.frames == 0) {
        error = "section: too short to measure a spectrum";
        return false;
    }
    out = std::move(a);
    return true;
}

std::array<double, kGridBands> levels_db(const Analysis& a) {
    std::array<double, kGridBands> l{};
    for (int i = 0; i < kGridBands; ++i)
        l[i] = std::clamp(db_of(a.spectrum.band_power[i]) - a.stats.lufs, -300.0, 200.0);
    return l;
}

void fill_measure(const Analysis& a, const std::string& source, MeasureReport& r) {
    r = MeasureReport();
    r.kind = ReportKind::Measure;
    r.source = source;
    r.sample_rate = a.signal.sample_rate;
    r.sections = a.signal.records;
    r.loudness.integrated_lufs = a.stats.lufs;
    r.loudness.lra_lu = a.stats.lra_lu;
    r.loudness.true_peak_dbtp = a.stats.true_peak_dbtp;
    r.loudness.crest_db = a.stats.crest_db;
    r.loudness.crest400_db = a.stats.crest400_db;
    r.stereo.correlation = a.stats.correlation;
    r.stereo.side_mid_db = a.stats.side_mid_db;
    for (std::size_t b = 0; b < kStereoBandCount; ++b) {
        const StereoSums& t = a.spectrum.stereo[b];
        r.stereo.bands.push_back({kStereoBands[b].name, correlation_of(t.ll, t.rr, t.lr),
                                  side_mid_db(t.ss, t.mm)});
    }
    const auto lv = levels_db(a);
    for (int i = 0; i < kGridBands; ++i) {
        Band b;
        b.center_hz = grid_center_hz(i);
        b.level_db = lv[i];
        b.target_db = std::max(lv[i], -200.0);   // the target's range is narrower than the level's
        r.bands.push_back(b);
    }
    apply_cut_here_rule(r);
}

void set_band_gains(MeasureReport& r, const std::array<double, kGridBands>& gain) {
    for (int i = 0; i < kGridBands; ++i) {
        Band& b = r.bands[i];
        double g = std::clamp(gain[i], -kGainLimitDb, kGainLimitDb);
        if (b.cut_here && g > 0.0) g = 0.0;
        b.gain_db = g;
        b.target_db = std::clamp(b.level_db + g, -200.0, 200.0);
    }
}

std::array<double, kToneBandCount> tone_shares_db(const SpectrumStats& s) {
    const auto p = tone_power(s);
    double total = 0.0;
    for (double v : p) total += v;
    std::array<double, kToneBandCount> d{};
    for (std::size_t b = 0; b < kToneBandCount; ++b) d[b] = db_of(p[b] / std::max(total, kPowerFloor));
    return d;
}

void set_tone(MeasureReport& r, const SpectrumStats& reference, const SpectrumStats& other,
              bool target_is_delta) {
    const auto ref = tone_shares_db(reference), oth = tone_shares_db(other);
    const double loudest = *std::max_element(ref.begin(), ref.end());
    r.tone.clear();
    for (std::size_t b = 0; b < kToneBandCount; ++b) {
        ToneBand t;
        t.name = kToneBands[b].name;
        t.delta_db = std::clamp(oth[b] - ref[b], -200.0, 200.0);
        t.target_db = target_is_delta ? t.delta_db : 0.0;
        t.cut_here = ref[b] < loudest - kCutHereBelowStrongestDb;
        if (t.cut_here) {
            t.delta_db = std::min(t.delta_db, 0.0);
            t.target_db = std::min(t.target_db, 0.0);
        }
        r.tone.push_back(t);
    }
}

}  // namespace sonora::analyze::measure::detail
