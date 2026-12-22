// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/learn.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "sonora/native/finisher.h"

namespace sonora::finisher::modern {

namespace {

constexpr double kSubBoostCentreHz = 34.64;  // geometric centre of 20-60 Hz

double geo_centre(const LearnTone& t) { return std::sqrt(t.lo_hz * t.hi_hz); }

bool finite_input(const LearnInput& in, std::string& error) {
    if (!std::isfinite(in.tolerance_db) || in.tolerance_db < 0.0) {
        error = "learn: tolerance is not a finite, non-negative number";
        return false;
    }
    for (const LearnTone& t : in.tone) {
        if (!std::isfinite(t.delta_db) || !(t.lo_hz > 0.0) || !(t.hi_hz > t.lo_hz) || !std::isfinite(t.hi_hz)) {
            error = "learn: a tone band is malformed or not finite";
            return false;
        }
    }
    for (const LearnLevel& l : in.spectrum) {
        if (!std::isfinite(l.hz) || !std::isfinite(l.level_db) || !(l.hz > 0.0)) {
            error = "learn: a spectrum band is not finite";
            return false;
        }
    }
    return true;
}

// Boost already spent under 60 Hz by the profile's own target and taste:
// the budget low_boost_max_db leaves for Learn (ADR-0356 section 11.1).
double sub_boost_spent(const ModernTonal& p) {
    double sum = 0.0;
    for (const TargetPoint& t : p.target)
        if (t.hz < kSubHz && t.gain_db > 0.0) sum += t.gain_db;
    for (const TasteEntry& e : p.taste)
        if (e.hz < kSubHz && e.gain_db > 0.0) sum += e.gain_db;
    return sum;
}

double sub_boost_allowed(const ModernTonal& p) {
    if (!(p.hpf_hz > 0.0) || p.hpf_hz > 0.5 * kSubBoostCentreHz) return 0.0;
    return std::max(0.0, p.low_boost_max_db - sub_boost_spent(p));
}

constexpr double kMostlyCut = 0.5;           // share of the band the profile removes
constexpr double kCutAttenuationPow = 0.0630957344480193;  // -12 dB as a power ratio

// Share of the band (log frequency) lying in a region the profile removes:
// below hpf_hz, above lpf_hz, or in a cut band. Log, because a tone band is
// an octave-wide idea.
double removed_share(const ModernTonal& p, const LearnTone& t) {
    std::vector<std::pair<double, double>> r;
    if (p.hpf_hz > 0.0) r.push_back({0.0, p.hpf_hz});
    if (p.lpf_hz > 0.0) r.push_back({p.lpf_hz, 1e12});
    for (const CutBand& c : p.cut)
        if (c.hi_hz > c.lo_hz) r.push_back({c.lo_hz, c.hi_hz});
    std::sort(r.begin(), r.end());
    double covered = 0.0, reach = t.lo_hz;
    for (const auto& iv : r) {
        const double lo = std::max(iv.first, reach), hi = std::min(iv.second, t.hi_hz);
        if (hi > lo) {
            covered += std::log(hi / lo);
            reach = hi;
        }
    }
    return covered / std::log(t.hi_hz / t.lo_hz);
}

// Power of the profile's own filters (2nd-order Butterworth high-pass; the
// low-pass edge is taken as the same order) at the band's geometric centre.
double filter_power(const ModernTonal& p, const LearnTone& t) {
    const double f = geo_centre(t);
    double pw = 1.0;
    if (p.hpf_hz > 0.0) {
        const double x4 = std::pow(f / p.hpf_hz, 4.0);
        pw *= x4 / (1.0 + x4);
    }
    if (p.lpf_hz > 0.0) pw /= 1.0 + std::pow(f / p.lpf_hz, 4.0);
    return pw;
}

bool inside_profile_cut(const ModernTonal& p, const LearnTone& t) {
    return removed_share(p, t) >= kMostlyCut || filter_power(p, t) < kCutAttenuationPow;
}

double tone_bias(const ModernTonal& p, const LearnInput& in, std::size_t i) {
    const LearnTone& t = in.tone[i];
    double d = t.delta_db;
    if ((t.cut_here || inside_profile_cut(p, t)) && d > 0.0) d = 0.0;   // an empty or filtered band is never boosted
    if (std::fabs(d) <= in.tolerance_db) return 0.0;
    d = std::clamp(d, -kLearnMaxDb, kLearnMaxDb);
    if (i == 0 && d > 0.0) d = std::min(d, sub_boost_allowed(p));
    return d;
}

// Is the taste entry's resonance still in this recording? The peak (or, for
// a boost, the dip) within +-1/6 octave against the mean of the bands
// between 1/6 and 1/2 octave away; found when it reaches half the entry's
// depth (plan C3).
void remeasure(const TasteEntry& e, const std::vector<LearnLevel>& spectrum, TasteVerdict& v) {
    double peak = -1e9, dip = 1e9, sum = 0.0;
    int near = 0, far = 0;
    for (const LearnLevel& l : spectrum) {
        const double oct = std::fabs(std::log2(l.hz / e.hz));
        if (oct <= kLearnWindowOct) {
            peak = std::max(peak, l.level_db);
            dip = std::min(dip, l.level_db);
            ++near;
        } else if (oct <= 0.5) {
            sum += l.level_db;
            ++far;
        }
    }
    if (near == 0 || far < 2) return;
    const double ref = sum / far;
    v.excess_db = e.gain_db < 0.0 ? peak - ref : ref - dip;
    v.found = v.excess_db >= 0.5 * std::fabs(e.gain_db);
}

}  // namespace

bool resolve(const ModernTonal& profile, const LearnInput& input, LearnResult& out, std::string& error) {
    if (!finite_input(input, error)) return false;
    out = LearnResult{};
    for (std::size_t i = 0; i < kLearnBands; ++i) {
        const LearnTone& band = input.tone[i];
        out.inside_profile_cut[i] = band.delta_db > input.tolerance_db && inside_profile_cut(profile, band);
        const double b = tone_bias(profile, input, i);
        out.bias_db[i] = static_cast<float>(b);
        if (b == 0.0) continue;
        const LearnTone& t = input.tone[i];
        out.at_target = false;
        out.moves.push_back({i, geo_centre(t), b, geo_centre(t) / (t.hi_hz - t.lo_hz)});
    }
    for (std::size_t k = 0; k < profile.taste.size(); ++k) {
        const TasteEntry& e = profile.taste[k];
        TasteVerdict v;
        v.index = k;
        v.origin = e.origin;
        if (e.origin == TasteOrigin::Generic) v.applied = true;
        else {
            v.suggested = true;
            remeasure(e, input.spectrum, v);
        }
        out.taste.push_back(v);
    }
    return true;
}

void bias_to_bands(const std::array<float, kLearnBands>& bias_db, const std::array<double, 24>& centres_hz,
                   std::array<double, 24>& out_db) noexcept {
    // Geometric centres of the tone bands, 20-60 .. 6000-16000 Hz.
    static constexpr double kEdges[kLearnBands + 1] = {20.0, 60.0, 150.0, 400.0, 2000.0, 6000.0, 16000.0};
    double lc[kLearnBands];
    for (std::size_t i = 0; i < kLearnBands; ++i) lc[i] = std::log(std::sqrt(kEdges[i] * kEdges[i + 1]));
    for (std::size_t b = 0; b < out_db.size(); ++b) {
        const double x = std::log(centres_hz[b]);
        double v;
        if (x <= lc[0]) v = bias_db[0];
        else if (x >= lc[kLearnBands - 1]) v = bias_db[kLearnBands - 1];
        else {
            std::size_t i = 0;
            while (x > lc[i + 1]) ++i;
            const double f = (x - lc[i]) / (lc[i + 1] - lc[i]);
            v = bias_db[i] + f * (bias_db[i + 1] - bias_db[i]);
        }
        out_db[b] = std::isfinite(v) ? v : 0.0;
    }
}

bool apply(Variant variant, ParamPort& port, const LearnResult& result, std::vector<ParamChange>& changes,
           std::string& error) {
    using namespace native::finisher_params;
    changes.clear();
    if (variant != Variant::Track) {
        error = "learn: only the Track Finisher has Learn slots";
        return false;
    }
    if (port.get(kTrackEngine) < 0.5f) {
        error = "learn: this instance is Classic; switch it to Modern first";
        return false;
    }
    if (result.at_target) return true;
    for (std::size_t i = 0; i < kLearnBands; ++i) {
        const auto index = static_cast<std::uint32_t>(kTrackLearnSub + i);
        const float before = port.get(index);
        const float after = std::clamp(result.bias_db[i], static_cast<float>(-kLearnMaxDb),
                                       static_cast<float>(kLearnMaxDb));
        if (before == after) continue;
        if (!port.set(index, after)) {
            for (const ParamChange& c : changes) port.set(c.index, c.before);
            changes.clear();
            error = "learn: the processor refused a parameter";
            return false;
        }
        changes.push_back({index, before, after});
    }
    return true;
}

}  // namespace sonora::finisher::modern
