// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/tone_match_meters.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace sonora::ui_tone_match {

Tone tone_of(analyze::Verdict v) noexcept {
    switch (v) {
    case analyze::Verdict::Green: return Tone::Within;
    case analyze::Verdict::Amber: return Tone::Close;
    case analyze::Verdict::Red: return Tone::Beyond;
    }
    return Tone::Beyond;
}

namespace {

enum class Unit { Db, Distance, Percent, Unitless, DbPer10 };

struct RowSpec {
    const char* family;
    const char* value;
    int meter;
    const char* label;
    Unit unit;
};

// Spec 2.4. The Cab meter reads the timbre family, the only one that sees
// the cabinet's texture.
constexpr RowSpec kRows[] = {
    {"spectrum", "fine_db", 0, "Spectrum, 1/12 oct, 80 Hz to 8 kHz", Unit::Db},
    {"timbre", "mfcc", 1, "Cab texture (MFCC 1-13 mean and std)", Unit::Distance},
    {"harmonics", "levels_db", 2, "Harmonics H2 to H7 (max)", Unit::Db},
    {"harmonics", "odd_even_db", 2, "Odd / even ratio", Unit::Db},
    {"harmonics", "slope_db_per_10db", 2, "Level slope (soft to loud, 10 dB apart)", Unit::DbPer10},
    {"dynamics", "crest_db", 3, "Envelope crest", Unit::Db},
    {"dynamics", "onset_sustain_db", 3, "Onset to sustain", Unit::Db},
    {"dynamics", "decay_ms", 3, "Decay 10 to 90 %", Unit::Percent},
    {"fizz", "flatness", 4, "Flatness above 5 kHz", Unit::Unitless},
    {"fizz", "level_db", 4, "Level 5 to 12 kHz rel. total", Unit::Db},
};

constexpr const char* kMeterNames[kMeterCount] = {"Spectrum", "Cab", "Distortion", "Dynamics", "Fizz"};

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

std::string with_unit(double v, Unit u) {
    if (!std::isfinite(v)) return "n/a";  // never a made-up number or a unit after nothing
    switch (u) {
    case Unit::Db: return number(v, 1) + " dB";
    case Unit::DbPer10: return number(v, 1) + " dB per 10 dB";
    case Unit::Distance: return number(v, 1);
    case Unit::Percent: return number(v * 100.0, 0) + " %";
    case Unit::Unitless: return number(v, 2);
    }
    return number(v, 1);
}

// distance / tolerance; a non-finite distance is the worst there is.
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

std::vector<MeterView> build_meters(const std::vector<analyze::FeatureResidual>& residuals, bool best_so_far,
                                    bool greyed) {
    std::vector<MeterView> meters(kMeterCount);
    Worst worst[kMeterCount];
    for (int i = 0; i < kMeterCount; ++i) {
        meters[i].name = kMeterNames[i];
        meters[i].best_so_far = best_so_far;
        meters[i].greyed = greyed;
        meters[i].readout = "not measured";
    }
    for (const auto& r : residuals) {
        const RowSpec* spec = find_row(r.family, r.value);
        if (!spec) continue;  // a family this window has no meter for
        MeterView& m = meters[static_cast<std::size_t>(spec->meter)];
        RowView row;
        row.label = spec->label;
        row.readout = with_unit(r.distance, spec->unit);
        row.tolerance = with_unit(r.tolerance, spec->unit);
        row.tone = tone_of(r.verdict);
        m.rows.push_back(std::move(row));
        const double q = ratio_of(r);
        Worst& w = worst[spec->meter];
        if (q > w.ratio) w = {&r, spec, q};
    }
    for (int i = 0; i < kMeterCount; ++i) {
        const Worst& w = worst[i];
        if (!w.res) continue;
        MeterView& m = meters[static_cast<std::size_t>(i)];
        m.tone = tone_of(w.res->verdict);
        m.word = tone_word(m.tone);
        m.readout = with_unit(w.res->distance, w.spec->unit);
        m.note = w.res->note;
        const double f = std::isfinite(w.ratio) ? w.ratio / 2.0 : 1.0;
        m.fill = f < 0.0 ? 0.0 : (f > 1.0 ? 1.0 : f);
    }
    return meters;
}

int count_within(const std::vector<MeterView>& meters) {
    int n = 0;
    for (const auto& m : meters) n += m.tone == Tone::Within ? 1 : 0;
    return n;
}

int count_not_within(const std::vector<MeterView>& meters) {
    int n = 0;
    for (const auto& m : meters) n += (m.tone == Tone::Close || m.tone == Tone::Beyond) ? 1 : 0;
    return n;
}

}  // namespace sonora::ui_tone_match
