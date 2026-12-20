// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/analyze/measure/spectral_measurer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "measure_core.h"

namespace sonora::analyze::measure {

namespace {

using detail::Analysis;

void note(CompareVerdict& v, const char* what, double distance, double tolerance) {
    if (std::fabs(distance) <= tolerance) return;
    char buf[160];
    std::snprintf(buf, sizeof buf, "%s: %+.2f off, tolerance %.2f", what, distance, tolerance);
    v.pass = false;
    v.failures.push_back(buf);
}

CompareVerdict judge(const MeasureReport& a, const MeasureReport& b, const MeasureReport& cmp) {
    const Tolerances& t = cmp.tolerances;
    CompareVerdict v;
    note(v, "lufs", b.loudness.integrated_lufs - a.loudness.integrated_lufs, t.lufs);
    note(v, "lra_lu", b.loudness.lra_lu - a.loudness.lra_lu, t.lra_lu);
    note(v, "crest_db", b.loudness.crest_db - a.loudness.crest_db, t.crest_db);
    note(v, "crest400_db", b.loudness.crest400_db - a.loudness.crest400_db, t.crest400_db);
    note(v, "correlation", b.stereo.correlation - a.stereo.correlation, t.correlation);
    note(v, "side_mid_db", b.stereo.side_mid_db - a.stereo.side_mid_db, t.side_mid_db);
    for (std::size_t i = 0; i < a.stereo.bands.size(); ++i) {
        const std::string n = std::string("stereo ") + a.stereo.bands[i].name;
        note(v, (n + " correlation").c_str(),
             b.stereo.bands[i].correlation - a.stereo.bands[i].correlation, t.correlation);
        note(v, (n + " side_mid_db").c_str(),
             b.stereo.bands[i].side_mid_db - a.stereo.bands[i].side_mid_db, t.side_mid_db);
    }
    // Scored where the reference A has energy, from the levels themselves:
    // the report's gain_db of a band B leaves empty is held at <= 0 by the
    // schema, and must not hide that B lacks what A has. A band A leaves
    // empty is skipped even if B has energy there.
    for (std::size_t i = 0; i < a.bands.size(); ++i) {
        if (a.bands[i].cut_here) continue;
        char name[48];
        std::snprintf(name, sizeof name, "band %.1f Hz", a.bands[i].center_hz);
        note(v, name, a.bands[i].level_db - b.bands[i].level_db, t.band_db);
    }
    for (const ToneBand& tb : cmp.tone) note(v, ("tone " + tb.name).c_str(), tb.delta_db, t.tone_band_db);
    return v;
}

bool analyze_pair(const MeasureRequest& a, const MeasureRequest& b, Analysis& ra, Analysis& rb,
                  std::string& error) {
    if (!detail::analyze(a, ra, error)) {
        error = "A: " + error;
        return false;
    }
    if (!detail::analyze(b, rb, error)) {
        error = "B: " + error;
        return false;
    }
    if (ra.signal.sample_rate != rb.signal.sample_rate) {
        error = "compare: A and B differ in sample rate";
        return false;
    }
    return true;
}

}  // namespace

bool SpectralMeasurer::measure(const MeasureRequest& request, MeasureReport& out,
                               std::string& error) {
    Analysis a;
    if (!detail::analyze(request, a, error)) return false;
    detail::fill_measure(a, request.source, out);
    return true;
}

bool SpectralMeasurer::compare(const MeasureRequest& a, const MeasureRequest& b,
                               MeasureReport& out, std::string& error) {
    CompareVerdict ignored;
    return compare_judged(a, b, out, ignored, error);
}

bool SpectralMeasurer::compare_judged(const MeasureRequest& a, const MeasureRequest& b,
                                      MeasureReport& out, CompareVerdict& verdict,
                                      std::string& error) {
    if (a.source.empty() || b.source.empty()) {
        error = "compare: source label is empty";
        return false;
    }
    Analysis ra, rb;
    if (!analyze_pair(a, b, ra, rb, error)) return false;
    MeasureReport rep_a, rep_b, cmp;
    detail::fill_measure(ra, a.source, rep_a);
    detail::fill_measure(rb, b.source, rep_b);
    cmp = rep_b;
    cmp.kind = ReportKind::Compare;
    cmp.source = a.source + " vs " + b.source;
    const auto la = detail::levels_db(ra);
    std::array<double, kGridBands> gain{};
    // cut_here follows the reference A, as the tone bands do: where A holds
    // no energy B is never asked to gain (the schema also holds the gain at
    // <= 0 wherever B is empty).
    for (int i = 0; i < kGridBands; ++i) {
        gain[i] = la[i] - cmp.bands[i].level_db;
        if (rep_a.bands[i].cut_here) gain[i] = std::min(gain[i], 0.0);
    }
    detail::set_band_gains(cmp, gain);
    detail::set_tone(cmp, ra.spectrum, rb.spectrum, false);
    verdict = judge(rep_a, rep_b, cmp);
    out = std::move(cmp);
    return true;
}

}  // namespace sonora::analyze::measure
