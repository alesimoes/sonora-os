// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_mix_balance/mix_balance_rows.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "sonora/analyze/mix_balance_search.h"
#include "sonora/ui_tone_match/tone_match_meters.h"

namespace sonora::ui_mix_balance {

namespace {

using analyze::kMixBands;
using analyze::MixBandArray;

std::string fmt(const char* f, double v) {
    if (!std::isfinite(v)) return "n/a";
    char b[64];
    std::snprintf(b, sizeof b, f, v);
    return b;
}

Tone tone_for(double distance, double tolerance) {
    if (!std::isfinite(distance)) return Tone::Beyond;
    return ui_tone_match::tone_of(analyze::verdict_for(distance, tolerance));
}

MixBandArray tilt_free(const MixBandArray& a) {
    double mean = 0.0;
    for (double v : a) mean += v;
    mean /= double(kMixBands);
    MixBandArray o{};
    for (std::size_t i = 0; i < kMixBands; ++i) o[i] = a[i] - mean;
    return o;
}

double clamp_pos(double db) { return std::max(-1.0, std::min(1.0, db / 4.0)); }

const analyze::FeatureResidual* worst_of(const std::vector<analyze::FeatureResidual>& rs, const char* family) {
    const analyze::FeatureResidual* worst = nullptr;
    double ratio = -1.0;
    for (const auto& r : rs) {
        if (r.family != family) continue;
        const double x = std::isfinite(r.distance) ? r.distance / std::max(r.tolerance, 1e-9) : HUGE_VAL;
        if (x > ratio) {
            ratio = x;
            worst = &r;
        }
    }
    return worst;
}

const analyze::MaskingCell* find_cell(const std::vector<analyze::MaskingCell>& cells, const analyze::MaskingCell& k) {
    for (const auto& c : cells)
        if (c.masker == k.masker && c.maskee == k.maskee && c.band == k.band) return &c;
    return nullptr;
}

double max_abs_gain(const analyze::ChainProposal& c, bool want_cut, bool want_boost) {
    double m = 0.0;
    for (const auto& s : c.steps) {
        if (s.plugin_id != "eq") continue;
        for (const auto& p : s.params) {
            const bool gain = p.id.size() > 5 && p.id.compare(p.id.size() - 5, 5, "_gain") == 0;
            if (!gain) continue;
            if (want_cut && p.value < 0.0) m = std::max(m, -p.value);
            if (want_boost && p.value > 0.0) m = std::max(m, p.value);
        }
    }
    return m;
}

}  // namespace

std::string erb_label(int band) {
    const double lo = analyze::masking_band_low_hz(band), hi = analyze::masking_band_high_hz(band);
    if (lo >= 1000.0) return fmt("%.1f", lo / 1000.0) + "-" + fmt("%.1f", hi / 1000.0) + " kHz";
    return fmt("%.0f", lo) + "-" + fmt("%.0f", hi) + " Hz";
}

std::string band_label(std::size_t b) {
    static const char* const kNames[kMixBands] = {"20-60 Hz",   "60-150 Hz",   "150-400 Hz", "400-1000 Hz",
                                                  "1-2.5 kHz", "2.5-6 kHz",   "6-12 kHz",   "12-20 kHz"};
    return b < kMixBands ? kNames[b] : "";
}

std::string verdict_chip(Tone t, double residual) {
    const char* w = ui_tone_match::tone_word(t);
    if (t == Tone::None) return "";
    return std::string(w) + " " + fmt("%+.1f dB", residual);
}

bool bus_eq_at_limit(const analyze::MixBalanceProposal& p, const analyze::MixLimits& lim) {
    return max_abs_gain(p.bus, true, true) >= lim.bus_eq_db - 1e-6;
}

std::vector<BandRowView> build_band_rows(const analyze::MixBalanceReport& r, const TargetLookup& lookup,
                                         const analyze::MixLimits& lim, const analyze::MixTolerances& tol) {
    MixBandArray target{};
    const bool have_target = lookup && lookup(r.target, target) && r.after.bus_spectrum.valid;
    const MixBandArray tt = tilt_free(target);
    const MixBandArray before = tilt_free(r.before.bus_spectrum.db);
    const MixBandArray after = tilt_free(r.after.bus_spectrum.db);
    const bool at_limit = bus_eq_at_limit(r.proposal, lim);
    std::vector<BandRowView> rows;
    for (std::size_t b = 0; b < kMixBands; ++b) {
        BandRowView v;
        v.name = band_label(b);
        v.tol = fmt("+-%.1f", tol.band_db);
        if (r.before.bus_spectrum.valid) v.before = fmt("%+.1f", before[b]);
        else v.before = "-";
        v.now = r.after.bus_spectrum.valid ? fmt("%+.1f", after[b]) : "-";
        v.target = have_target ? fmt("%+.1f", tt[b]) : "-";
        v.has_target = have_target;
        if (have_target) {
            const double residual = after[b] - tt[b];
            v.tone = tone_for(std::fabs(residual), tol.band_db);
            v.word = ui_tone_match::tone_word(v.tone);
            v.chip = verdict_chip(v.tone, residual);
            v.before_pos = clamp_pos(before[b] - tt[b]);
            v.now_pos = clamp_pos(residual);
            if (v.tone != Tone::Within)
                v.note = (at_limit ? "limit: Bus EQ " + fmt("%.0f", lim.bus_eq_db) + " dB reached. " : std::string()) +
                         "Residual " + fmt("%.1f", std::fabs(residual)) + " dB.";
        }
        rows.push_back(std::move(v));
    }
    return rows;
}

bool worst_band_miss(const analyze::MixBalanceReport& r, const TargetLookup& lookup, const analyze::MixTolerances& tol,
                     BandMiss& out) {
    MixBandArray target{};
    if (!lookup || !lookup(r.target, target) || !r.after.bus_spectrum.valid || !r.before.bus_spectrum.valid)
        return false;
    const MixBandArray tt = tilt_free(target), before = tilt_free(r.before.bus_spectrum.db),
                       after = tilt_free(r.after.bus_spectrum.db);
    double worst = tol.band_db;
    bool any = false;
    for (std::size_t b = 0; b < kMixBands; ++b) {
        const double res = std::fabs(after[b] - tt[b]);
        if (res > worst) {
            worst = res;
            out.band = b;
            out.residual = res;
            out.needed = before[b] - tt[b];
            any = true;
        }
    }
    return any;
}

std::vector<MetricRowView> build_metric_rows(const analyze::MixBalanceReport& r, const NameOf& name,
                                             const analyze::MixTolerances& tol, const analyze::MixLimits& lim) {
    (void)lim;
    struct Spec {
        const char* family;
        const char* title;
        std::string limit;
    };
    const Spec specs[] = {{"masking", "Masking", "improve " + fmt("%.0f", tol.masking_improve_db) + " dB"},
                          {"band_dynamics", "Band dynamics", "within " + fmt("%.0f", tol.dynamics_db) + " dB"},
                          {"crest", "Crest", "limit " + fmt("%.0f", tol.crest_max_reduction_db) + " dB"},
                          {"loudness", "Loudness", "held +-" + fmt("%.1f", tol.loudness_lu) + " LU"}};
    std::vector<MetricRowView> rows;
    for (const auto& s : specs) {
        MetricRowView m;
        m.name = s.title;
        m.limit = s.limit;
        const analyze::FeatureResidual* w = worst_of(r.proposal.residuals, s.family);
        if (!w) {
            m.readout = "not measured";
            rows.push_back(std::move(m));
            continue;
        }
        m.tone = tone_for(w->distance, w->tolerance);
        m.word = ui_tone_match::tone_word(m.tone);
        const std::string fam = s.family;
        if (fam == "masking") m.readout = "worst " + name(w->value);
        else if (fam == "loudness") m.readout = "integrated " + fmt("%.1f", w->distance) + " LU";
        else m.readout = (fam == "crest" ? "broadband " : "bus ") + fmt("%.1f", w->distance) + " dB";
        m.chip = std::string(m.word) + " " + fmt(fam == "loudness" ? "%.1f LU" : "%.1f dB", w->distance);
        m.note = m.tone == Tone::Within ? std::string() : w->note;
        m.fill = std::isfinite(w->distance) ? std::min(1.0, w->distance / (2.0 * std::max(w->tolerance, 1e-9))) : 1.0;
        rows.push_back(std::move(m));
    }
    return rows;
}

std::vector<PairRowView> build_pair_rows(const analyze::MixBalanceReport& r, const NameOf& name,
                                         const std::string& leader, std::size_t max_rows, std::size_t& total) {
    std::vector<const analyze::MaskingCell*> cells;
    for (const auto& c : r.before.masking)
        if (c.contested_fraction > 0.0) cells.push_back(&c);
    std::stable_sort(cells.begin(), cells.end(),
                     [](const auto* a, const auto* b) { return a->contested_db > b->contested_db; });
    total = cells.size();
    std::vector<PairRowView> rows;
    for (const auto* c : cells) {
        if (max_rows && rows.size() >= max_rows) break;
        const analyze::MaskingCell* now = find_cell(r.after.masking, *c);
        const double was = c->contested_db, is = now ? now->contested_db : 0.0;
        PairRowView p;
        p.names = name(c->masker) + " masks " + name(c->maskee);
        p.band = erb_label(c->band);
        p.contested = fmt("%.0f", c->contested_fraction * 100.0) + " % to " +
                      fmt("%.0f", (now ? now->contested_fraction : 0.0) * 100.0) + " %";
        if (is <= analyze::kMaskingClearedDb || was - is >= 3.0) p.tone = Tone::Within;
        else if (was - is > 0.0) p.tone = Tone::Close;
        else p.tone = Tone::Beyond;
        p.word = ui_tone_match::tone_word(p.tone);
        p.leader_kept = !leader.empty() && (c->masker == leader || c->maskee == leader);
        rows.push_back(std::move(p));
    }
    return rows;
}

std::vector<LimitChipView> build_limit_chips(const analyze::MixBalanceProposal& p, const analyze::MixLimits& lim) {
    auto chip = [](const std::string& name, double used, double limit) {
        LimitChipView c;
        c.name = name;
        c.used = fmt("%.1f", used);
        c.fraction = limit > 0.0 ? std::min(1.0, used / limit) : 0.0;
        c.at_limit = used >= limit - 1e-6;
        return c;
    };
    double cut = 0.0, boost = 0.0;
    for (const auto& t : p.tracks) {
        cut = std::max(cut, max_abs_gain(t.chain, true, false));
        boost = std::max(boost, max_abs_gain(t.chain, false, true));
    }
    LimitChipView gr;  // the report carries no gain reduction: not shown as a zero
    gr.name = "GR " + fmt("%.0f", lim.multiband_max_gr_db) + " dB";
    gr.used = "-";
    return {gr, chip("Bus EQ " + fmt("%.0f", lim.bus_eq_db) + " dB", max_abs_gain(p.bus, true, true), lim.bus_eq_db),
            chip("Cut " + fmt("%.0f", lim.track_cut_db) + " dB", cut, lim.track_cut_db),
            chip("Boost " + fmt("%.0f", lim.track_boost_db) + " dB", boost, lim.track_boost_db)};
}

}  // namespace sonora::ui_mix_balance
