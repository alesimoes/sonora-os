// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/drum_meters.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "sonora/ui_tone_match/tone_match_meters.h"

namespace sonora::ui_tone_match {

namespace {

enum class Unit { Db, Ms, Percent, Unitless };

struct RowSpec {
    const char* family;
    const char* value;
    const char* meter;
    const char* label;
    Unit unit;
};

// The registry's drum rows (tone_features.h). A row whose family the class
// does not measure never arrives, so one table serves both classes.
constexpr RowSpec kRows[] = {
    {"attack", "rise_ms", "Attack", "Rise 10 to 90 %", Unit::Ms},
    {"attack", "prominence_db", "Attack", "Peak over the 50 ms level", Unit::Db},
    {"body", "level_db", "Body", "Body mode level rel. total", Unit::Db},
    {"sub", "level_db", "Sub", "30 to 60 Hz level rel. total", Unit::Db},
    {"click_wires", "level_db", "Click", "2 to 6 kHz level", Unit::Db},
    {"click_wires", "flatness", "Wires", "Noise flatness", Unit::Unitless},
    {"ring", "level_db", "Ring", "Ring level, 200 Hz to 1 kHz", Unit::Db},
    {"decay", "t20_ms", "Decay", "Time to fall 20 dB", Unit::Percent},
    {"hit_spectrum", "fine_db", "Spectrum", "1/12 oct, 30 Hz to 12 kHz, mean removed", Unit::Db},
    {"saturation", "crest_db", "Saturation", "Crest of the hit", Unit::Db},
    {"saturation", "h2_h3_db", "Saturation", "H2 and H3 rel. H1 (max)", Unit::Db},
};

const char* const kKickMeters[] = {"Attack", "Body", "Sub", "Click", "Decay", "Spectrum", "Saturation"};
const char* const kSnareMeters[] = {"Attack", "Body", "Wires", "Ring", "Decay", "Spectrum", "Saturation"};

// The snare's level row belongs to the wires meter, the kick's to the click.
const char* meter_of(const RowSpec& r, analyze::InstrumentClass cls) {
    if (std::strcmp(r.family, "click_wires") == 0 && cls == analyze::InstrumentClass::Snare) return "Wires";
    return r.meter;
}

const RowSpec* find_row(const std::string& family, const std::string& value) {
    for (const auto& r : kRows)
        if (family == r.family && value == r.value) return &r;
    return nullptr;
}

std::string number(double v, int decimals) {
    if (!std::isfinite(v)) return "n/a";
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    return buf;
}

// While the search runs its scores are multiples of each tolerance, not
// measured values: they are said so, never given a unit they do not have.
std::string with_unit(double v, Unit u, bool in_tolerances) {
    if (!std::isfinite(v)) return "n/a";
    if (in_tolerances) return number(v, 2) + " x tolerance";
    switch (u) {
    case Unit::Db: return number(v, 1) + " dB";
    case Unit::Ms: return number(v, 2) + " ms";
    case Unit::Percent: return number(v * 100.0, 0) + " %";
    case Unit::Unitless: return number(v, 2);
    }
    return number(v, 1);
}

double ratio_of(const analyze::FeatureResidual& r) {
    if (!std::isfinite(r.distance)) return HUGE_VAL;
    return r.distance / r.tolerance;
}

struct Worst {
    const analyze::FeatureResidual* res = nullptr;
    const RowSpec* spec = nullptr;
    double ratio = -1.0;
};

}  // namespace

std::vector<MeterView> build_drum_meters(analyze::InstrumentClass cls,
                                         const std::vector<analyze::FeatureResidual>& residuals,
                                         bool best_so_far, bool greyed) {
    std::vector<MeterView> meters;
    if (cls == analyze::InstrumentClass::Guitar) return meters;
    const bool snare = cls == analyze::InstrumentClass::Snare;
    const char* const* names = snare ? kSnareMeters : kKickMeters;
    const std::size_t n = 7;
    std::vector<Worst> worst(n);
    for (std::size_t i = 0; i < n; ++i) {
        MeterView m;
        m.name = names[i];
        m.best_so_far = best_so_far;
        m.greyed = greyed;
        m.readout = "not measured";
        meters.push_back(std::move(m));
    }
    for (const auto& r : residuals) {
        const RowSpec* spec = find_row(r.family, r.value);
        if (!spec) continue;  // body.f0_hz and the like: reported, never a meter
        const std::string target = meter_of(*spec, cls);
        for (std::size_t i = 0; i < n; ++i) {
            if (meters[i].name != target) continue;
            RowView row;
            row.label = spec->label;
            row.readout = with_unit(r.distance, spec->unit, best_so_far);
            row.tolerance = with_unit(r.tolerance, spec->unit, best_so_far);
            row.tone = tone_of(r.verdict);
            meters[i].rows.push_back(std::move(row));
            const double q = ratio_of(r);
            if (q > worst[i].ratio) worst[i] = {&r, spec, q};
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        const Worst& w = worst[i];
        if (!w.res) continue;
        MeterView& m = meters[i];
        m.tone = tone_of(w.res->verdict);
        m.word = tone_word(m.tone);
        m.readout = with_unit(w.res->distance, w.spec->unit, best_so_far);
        m.note = w.res->note;
        const double f = std::isfinite(w.ratio) ? w.ratio / 2.0 : 1.0;
        m.fill = f < 0.0 ? 0.0 : (f > 1.0 ? 1.0 : f);
    }
    return meters;
}

}  // namespace sonora::ui_tone_match
