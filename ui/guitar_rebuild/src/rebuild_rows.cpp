// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_guitar_rebuild/rebuild_rows.h"

#include <cmath>
#include <cstdio>

#include "sonora/ui_guitar_rebuild/rebuild_verdict.h"

namespace sonora::ui_guitar_rebuild {

namespace {

using api::RebuildRegion;

constexpr Key kRegionKeys[] = {Key::RegionLow, Key::RegionBody, Key::RegionLowMid,
                               Key::RegionPresence, Key::RegionBite, Key::RegionFizz};

std::string t(Lang l, Key k) { return text(l, k); }

std::string khz(double hz, Lang l) {
    const double k = hz / 1000.0;
    return number(k, std::fabs(k - std::round(k)) < 0.05 ? 0 : 1, l, false);
}

// "80-150 Hz", "500-1.2k", "1.2-3.5k", "5-9k ceiling".
std::string range_text(RebuildRegion r, Lang l) {
    const double lo = api::rebuild_region_low_hz(r), hi = api::rebuild_region_high_hz(r);
    if (lo < 1000.0 && hi < 1000.0) return number(lo, 0, l, false) + "-" + number(hi, 0, l, false) + " Hz";
    std::string s = (lo < 1000.0 ? number(lo, 0, l, false) : khz(lo, l)) + "-" + khz(hi, l) + "k";
    if (r == RebuildRegion::Fizz) s += " " + t(l, Key::FizzCeiling);
    return s;
}

IndexRow index_row(Key name, double value, Lang l) {
    IndexRow r;
    r.name = t(l, name);
    r.value = number(value, 1, l, true) + " dB";
    r.limit = number(kIndexLimitDb, 1, l, true) + " dB";
    r.verdict = index_verdict(value);
    r.verdict_word = verdict_word(l, r.verdict);
    return r;
}

std::string kind_text(api::RebuildEqKind k, Lang l) {
    switch (k) {
    case api::RebuildEqKind::Bell: return t(l, Key::KindBell);
    case api::RebuildEqKind::LowShelf: return t(l, Key::KindLowShelf);
    case api::RebuildEqKind::HighShelf: return t(l, Key::KindHighShelf);
    case api::RebuildEqKind::HighPass: return t(l, Key::KindHighPass);
    case api::RebuildEqKind::LowPass: return t(l, Key::KindLowPass);
    }
    return {};
}

}  // namespace

const char* verdict_word(Lang lang, Verdict v) {
    switch (v) {
    case Verdict::Within: return text(lang, Key::Within);
    case Verdict::Beyond: return text(lang, Key::Beyond);
    case Verdict::None: break;
    }
    return text(lang, Key::NoVerdict);
}

std::vector<MeterRow> meter_rows(const ResultInput& in) {
    const Lang l = in.lang;
    std::vector<MeterRow> rows;
    for (std::size_t i = 0; i < api::kRebuildRegionCount; ++i) {
        const auto region = static_cast<RebuildRegion>(i);
        MeterRow m;
        m.name = t(l, kRegionKeys[i]);
        m.range = range_text(region, l);
        m.ceiling = region == RebuildRegion::Fizz;
        m.now_db = in.proposal.current.band_db[i];
        m.target_db = in.proposal.target.band_db[i];
        m.after_db = in.proposal.predicted.measure.band_db[i];
        m.has_after = true;
        m.now = number(m.now_db, 1, l, true);
        m.target = number(m.target_db, 1, l, true);
        m.after = number(m.after_db, 1, l, true);
        m.verdict = region_verdict(m.ceiling, m.after_db, m.target_db, in.proposal.tolerance_db);
        m.verdict_word = verdict_word(l, m.verdict);
        m.accessible = m.name + ", " + m.range + ", " + t(l, Key::RowNow) + " " + m.now + " dB, " +
                       t(l, Key::RowTarget) + " " + m.target + " dB, " + t(l, Key::RowAfter) + " " + m.after +
                       " dB, " + m.verdict_word;
        rows.push_back(std::move(m));
    }
    return rows;
}

IndexRow mud_row(const ResultInput& in) {
    return index_row(Key::Mud, in.proposal.predicted.measure.mud_index_db - in.proposal.target.mud_index_db, in.lang);
}

IndexRow harsh_row(const ResultInput& in) {
    return index_row(Key::Harsh, in.proposal.predicted.measure.harsh_index_db - in.proposal.target.harsh_index_db, in.lang);
}

std::vector<std::string> eq_rows(const ResultInput& in) {
    const Lang l = in.lang;
    std::vector<std::string> rows;
    for (const auto& b : in.proposal.corrective_eq) {
        const bool pass = b.kind == api::RebuildEqKind::HighPass || b.kind == api::RebuildEqKind::LowPass;
        rows.push_back(kind_text(b.kind, l) + "   " + number(b.freq_hz, 0, l, false) + " Hz  " +
                       (pass ? std::string("-") : number(b.gain_db, 1, l, true) + " dB") + "  Q " +
                       number(b.q, 1, l, false));
    }
    return rows;
}

std::vector<LayerCardView> layer_cards(const ResultInput& in) {
    const Lang l = in.lang;
    std::vector<LayerCardView> cards;
    for (const auto& y : in.proposal.layers) {
        LayerCardView c;
        c.name = y.name;
        c.band = subst(subst(t(l, Key::RowBand), "low", number(y.low_hz, 0, l, false)), "high",
                      number(y.high_hz, 0, l, false));
        c.notch = y.notch ? subst(subst(subst(t(l, Key::RowNotch), "hz", number(y.notch_hz, 0, l, false)), "db",
                                      number(y.notch_db, 1, l, true)),
                                 "q", number(y.notch_q, 1, l, false))
                          : t(l, Key::RowNoNotch);
        c.drive = subst(t(l, Key::RowDrive), "db", number(y.drive_db, 1, l, false));
        c.send = subst(t(l, Key::RowSend), "db", number(y.send_db, 1, l, true));
        c.width = subst(t(l, Key::RowWidth), "pct", number(y.width_pct, 0, l, false));
        if (y.width_pct == 100.0) c.width += " " + t(l, Key::RowNoImager);
        c.accessible = c.name + ", " + c.band + ", " + c.notch + ", " + c.drive + ", " + c.send + ", " + c.width;
        cards.push_back(std::move(c));
    }
    return cards;
}

void summary_line(const ResultInput& in, std::string& line, bool& loudness_over, bool& correlation_under) {
    const Lang l = in.lang;
    const double lu = in.proposal.predicted.loudness_delta_lu, corr = in.proposal.predicted.low_mono_correlation;
    loudness_over = std::fabs(lu) > kLoudnessLimitLu;
    correlation_under = corr < kMonoCorrelationMin;
    line = subst(subst(t(l, Key::SummaryLoudness), "lu", number(lu, 1, l, true)), "corr", number(corr, 2, l, false));
}

std::vector<std::string> curve_rows(const ResultInput& in) {
    const Lang l = in.lang;
    std::vector<std::string> rows;
    for (std::size_t i = 0; i < api::kRebuildRegionCount; ++i)
        rows.push_back(t(l, kRegionKeys[i]) + ": " + t(l, Key::RowNow) + " " +
                       number(in.proposal.current.band_db[i], 1, l, true) + ", " + t(l, Key::RowTarget) + " " +
                       number(in.proposal.target.band_db[i], 1, l, true) + ", " + t(l, Key::RowAfter) + " " +
                       number(in.proposal.predicted.measure.band_db[i], 1, l, true));
    return rows;
}

std::vector<CurvePoint> curve_points(const ResultInput& in) {
    const api::RebuildProposal& p = in.proposal;
    const api::RebuildCurve &now = p.current.curve, &target = p.target.curve, &after = p.predicted.measure.curve;
    std::vector<CurvePoint> pts;
    const std::size_t n = target.db.size();
    if (n == 0 || now.db.size() != n || after.db.size() != n) return pts;
    // The plot is a few hundred pixels wide: every k-th point of the fine grid
    // (the contract keeps the detail; nothing here changes a value).
    const std::size_t stride = (n + kMaxPlotPoints - 1) / kMaxPlotPoints;
    for (std::size_t i = 0; i < n; i += stride) {
        CurvePoint c;
        c.hz = api::rebuild_curve_hz(target.points_per_octave, i);
        c.now_db = now.db[i];
        c.target_db = target.db[i];
        c.after_db = after.db[i];
        c.remaining_db = c.target_db - c.after_db;   // the contract's residual: positive = still under
        pts.push_back(c);
    }
    return pts;
}

}  // namespace sonora::ui_guitar_rebuild
