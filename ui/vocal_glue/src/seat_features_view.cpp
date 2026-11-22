// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_vocal_glue/seat_features_view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sonora::ui_vocal_glue {

namespace {

using analyze::SeatValue;
using analyze::Verdict;

std::string fmt(const char* f, double a, double b = 0.0) {
    char buf[96];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}

Tone tone_of(Verdict v) {
    switch (v) {
    case Verdict::Green: return Tone::Within;
    case Verdict::Amber: return Tone::Close;
    case Verdict::Red: return Tone::Beyond;
    }
    return Tone::Beyond;
}

const char* word_of(Tone t) {
    switch (t) {
    case Tone::Within: return "WITHIN";
    case Tone::Close: return "CLOSE";
    case Tone::Beyond: return "BEYOND";
    case Tone::None: break;
    }
    return "";
}

struct Row {
    const char* field;
    const char* name;
    SeatValue analyze::VocalSeatFeatures::*member;
    const char* readout;  // one %f
};

constexpr Row kRows[kSeatFeatureCount] = {
    {"vocal_to_bed_lu", "Vocal to bed", &analyze::VocalSeatFeatures::vocal_to_bed_lu, "%+.1f LU"},
    {"level_iqr_lu", "Level spread", &analyze::VocalSeatFeatures::level_iqr_lu, "%.1f LU"},
    {"masking_loss_db", "Masking", &analyze::VocalSeatFeatures::masking_loss_db, "%.1f dB"},
    {"tonal_rms_db", "Tonal balance", &analyze::VocalSeatFeatures::tonal_rms_db, "%.1f dB"},
    {"sibilance_db", "Sibilance", &analyze::VocalSeatFeatures::sibilance_db, "%.1f dB"},
    {"crest_db", "Crest", &analyze::VocalSeatFeatures::crest_db, "%.1f dB"},
    {"direct_to_reverb_db", "Direct to reverb", &analyze::VocalSeatFeatures::direct_to_reverb_db, "%.1f dB"},
    {"reverb_rt60_s", "Reverb RT60", &analyze::VocalSeatFeatures::reverb_rt60_s, "%.2f s"},
    {"ducking_db", "Ducking", &analyze::VocalSeatFeatures::ducking_db, "%.1f dB"},
};

void describe(const std::string& field, const analyze::VocalSeatTolerances& t, FeatureRowView& r) {
    if (field == "vocal_to_bed_lu") {
        r.target = fmt("%+.0f +/- %.0f LU", t.vocal_to_bed_target_lu, t.vocal_to_bed_tol_lu);
        r.rule = "target " + fmt("%+.1f", t.vocal_to_bed_target_lu) + " LU, within " + fmt("%.1f", t.vocal_to_bed_tol_lu) +
                 " LU; amber up to twice that";
        return;
    }
    if (field == "crest_db" || field == "direct_to_reverb_db") {
        const bool crest = field == "crest_db";
        const double lo = crest ? t.crest_min_db : t.dr_min_db, hi = crest ? t.crest_max_db : t.dr_max_db;
        r.target = fmt("%.0f to %.0f dB", lo, hi);
        r.rule = "band " + r.target + "; amber up to twice the half width " + fmt("%.1f", (hi - lo) / 2) + " dB";
        return;
    }
    const struct { const char* f; double max; const char* unit; } c[] = {
        {"level_iqr_lu", t.level_iqr_max_lu, "LU"},     {"masking_loss_db", t.masking_loss_max_db, "dB"},
        {"tonal_rms_db", t.tonal_rms_max_db, "dB"},     {"sibilance_db", t.sibilance_max_db, "dB"},
        {"reverb_rt60_s", t.rt60_max_s, "s"},           {"ducking_db", t.ducking_max_db, "dB"},
    };
    for (const auto& x : c)
        if (field == x.f) {
            r.target = "<= " + fmt("%g", x.max) + " " + x.unit;
            r.rule = "ceiling " + fmt("%g", x.max) + " " + x.unit + ": amber up to " + fmt("%g", 2 * x.max) + " " + x.unit;
        }
}

}  // namespace

std::vector<FeatureRowView> build_feature_rows(const analyze::VocalSeatFeatures& f,
                                               const analyze::VocalSeatTolerances& t,
                                               const std::vector<analyze::FeatureResidual>& notes,
                                               bool ducking_judged) {
    const auto residuals = analyze::seat_residuals(f, t);
    std::vector<FeatureRowView> out;
    for (const Row& row : kRows) {
        FeatureRowView r;
        r.field = row.field;
        r.name = row.name;
        describe(r.field, t, r);
        const SeatValue& v = f.*row.member;
        const bool ducking = r.field == "ducking_db";
        if (ducking && !ducking_judged) {
            r.readout = "off, not judged";
            r.target.clear();
            out.push_back(r);
            continue;
        }
        if (!v.valid) {
            r.readout = "not measured";
            out.push_back(r);
            continue;
        }
        r.readout = fmt(row.readout, v.value);
        const auto it = std::find_if(residuals.begin(), residuals.end(),
                                     [&](const analyze::FeatureResidual& x) { return x.value == r.field; });
        if (it != residuals.end()) {
            r.tone = tone_of(it->verdict);
            r.word = word_of(r.tone);
            r.fill = std::min(1.0, std::max(0.0, it->distance / (2.0 * it->tolerance)));
            r.judged = true;
        }
        const auto n = std::find_if(notes.begin(), notes.end(),
                                    [&](const analyze::FeatureResidual& x) { return x.value == r.field; });
        if (n != notes.end()) r.note = n->note;
        out.push_back(r);
    }
    return out;
}

}  // namespace sonora::ui_vocal_glue
