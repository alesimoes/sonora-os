// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/tonal_profile.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace sonora::finisher::modern {

namespace {

dsp::Shape shape_of(BandKind k) noexcept {
    switch (k) {
        case BandKind::LowShelf: return dsp::Shape::LowShelf;
        case BandKind::HighShelf: return dsp::Shape::HighShelf;
        case BandKind::Bell:
        case BandKind::Notch: break;
    }
    return dsp::Shape::Peak;
}

bool in_cut(const ModernTonal& t, double hz) noexcept {
    for (const CutBand& c : t.cut)
        if (hz >= c.lo_hz && hz <= c.hi_hz) return true;
    return false;
}

bool is_sub_boost(const TonalSection& s) noexcept {
    return s.on && s.spec.gain_db > 0.0 && s.spec.freq_hz < kSubHz;
}

// The boosts that lift [lo, hi] somewhere, scaled by k (dB scaled: a bell's
// or shelf's level in dB is monotone in its gain).
TonalDesign scale_lifting(const TonalDesign& base, const CutBand& c, double k) noexcept {
    TonalDesign d = base;
    for (TonalSection& s : d) {
        if (!s.on || !(s.spec.gain_db > 0.0) || s.spec.shape == dsp::Shape::HighPass) continue;
        TonalDesign one{};
        one[0] = s;
        if (max_db_in(one, c.lo_hz, c.hi_hz) <= 0.0) continue;
        s.spec.gain_db *= k;
        if (s.spec.gain_db <= 0.0) s.on = false;
    }
    return d;
}

// Rail 3, measured: bisection on the common factor, 40 steps (1e-12).
bool hold_cut_band(TonalDesign& d, const CutBand& c) noexcept {
    if (!(c.hi_hz > c.lo_hz) || max_db_in(d, c.lo_hz, c.hi_hz) <= kCutToleranceDb) return false;
    double lo = 0.0, hi = 1.0;
    for (int i = 0; i < 40; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (max_db_in(scale_lifting(d, c, mid), c.lo_hz, c.hi_hz) <= kCutToleranceDb) lo = mid;
        else hi = mid;
    }
    d = scale_lifting(d, c, lo);
    return true;
}

}  // namespace

TonalDesign design_tonal(const ModernTonal& t, bool recording, TonalRails* rails) {
    TonalDesign d{};
    TonalRails r;
    if (t.hpf_hz > 0.0) {
        d[0].on = true;
        d[0].spec = {dsp::Shape::HighPass, t.hpf_hz, 0.7071067811865476, 0.0};
    }
    for (std::size_t i = 0; i < t.taste.size() && i + 1 < kTonalSlots; ++i) {
        const TasteEntry& e = t.taste[i];
        TonalSection& s = d[i + 1];
        s.spec = {shape_of(e.kind), e.hz, e.q, e.gain_db};
        s.on = e.origin == TasteOrigin::Generic || recording;
        if (!s.on) continue;
        const bool hpf_ok = t.hpf_hz > 0.0 && t.hpf_hz <= 0.5 * e.hz;
        if ((is_sub_boost(s) && !hpf_ok) || (e.gain_db > 0.0 && in_cut(t, e.hz))) {
            s.on = false;
            ++r.dropped;
        }
    }
    double sub = 0.0;
    for (const TonalSection& s : d)
        if (is_sub_boost(s)) sub += s.spec.gain_db;
    if (sub > t.low_boost_max_db) {
        const double k = t.low_boost_max_db > 0.0 ? t.low_boost_max_db / sub : 0.0;
        for (TonalSection& s : d)
            if (is_sub_boost(s)) {
                s.spec.gain_db *= k;
                if (s.spec.gain_db <= 0.0) s.on = false;
            }
        r.scaled = true;
        sub = t.low_boost_max_db > 0.0 ? t.low_boost_max_db : 0.0;
    }
    for (const CutBand& c : t.cut)
        if (hold_cut_band(d, c)) r.cut_scaled = true;
    sub = 0.0;
    for (const TonalSection& s : d)
        if (is_sub_boost(s)) sub += s.spec.gain_db;
    r.sub_boost_db = sub;
    if (rails != nullptr) *rails = r;
    return d;
}

double target_db(const TonalDesign& d, double hz) noexcept {
    double db = 0.0;
    for (const TonalSection& s : d)
        if (s.on) db += 20.0 * std::log10(std::abs(dsp::analog_response(s.spec, hz)));
    return db;
}

double max_db_in(const TonalDesign& d, double lo_hz, double hi_hz) noexcept {
    constexpr int kPoints = 48;
    double peak = -1e9;
    for (int i = 0; i <= kPoints; ++i) {
        const double f = lo_hz * std::pow(hi_hz / lo_hz, static_cast<double>(i) / kPoints);
        peak = std::max(peak, target_db(d, f));
    }
    return peak;
}

bool is_identity(const TonalDesign& d) noexcept {
    for (const TonalSection& s : d)
        if (s.on) return false;
    return true;
}

}  // namespace sonora::finisher::modern
