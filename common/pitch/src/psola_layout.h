// SPDX-License-Identifier: GPL-3.0-or-later
//
// Private to psola_render.cpp (ADR-0360 section 4): where the grains go.
//   - Zones: the samples on which a curve differs from 1.
//   - Marks: the analysis marks as the render uses them.
//   - Layout: the synthesis marks. On an analysis mark where the pitch curve
//     is 1; drifting where it is not, by integrating ratio x source phase,
//     and landing on an analysis mark again where the curve returns to 1.
// psola_render.cpp's header says how the invariants follow. Offline: allocates.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "psola_grain.h"
#include "sonora/pitch/contour_shifter.h"

namespace sonora::pitch::psola {

// Marks further apart than this (40 Hz) are not one voiced run.
constexpr double kLowestHz = 40.0;
// Steps of the phase integral per source cycle. The ratio is linear over a
// frame, which is about a cycle long: 32 trapezoids a cycle follow it closely.
constexpr int kPhaseSteps = 32;
// The landing offset tapers over this part of the stretch at each end, and
// over no more than this many cycles: a long note keeps its offset small.
constexpr double kLandingTaper = 0.25;
constexpr double kLandingTaperCycles = 12.0;

// The sample ranges on which the pitch or the formant curve differs from 1.
struct Zones {
    std::vector<std::pair<double, double>> spans;

    Zones(const RenderCurves& c, std::size_t length) {
        const double hop = double(c.hop), end = double(length);
        for (std::size_t i = 0; i < c.frames(); ++i) {
            if (c.pitch_ratio[i] == 1.0f && c.formant_ratio[i] == 1.0f) continue;
            const double from = i == 0 ? 0.0 : double(i - 1) * hop;
            const double to = std::min(end, double(i + 1) * hop);
            if (!spans.empty() && from <= spans.back().second) {
                spans.back().second = to;
            } else {
                spans.emplace_back(from, to);
            }
        }
    }

    // The span holding `at`; between two spans, both (a stretch too short
    // to hold a plain mark pair is not owed identity). False outside them all.
    bool around(double at, double& from, double& to) const {
        const auto next = std::upper_bound(
            spans.begin(), spans.end(), at,
            [](double v, const std::pair<double, double>& s) { return v < s.first; });
        if (next == spans.begin()) return false;
        const auto here = next - 1;
        if (at <= here->second) {
            from = here->first, to = here->second;
            return true;
        }
        if (next == spans.end()) return false;
        from = here->first, to = next->second;
        return true;
    }

    double end_of(double at) const {
        double from = 0.0, to = at;
        return around(at, from, to) ? to : at;
    }
};

// The analysis marks as the render uses them: fractional, with an unvoiced
// mark at each end of the audio so every sample lies between two marks.
struct Marks {
    std::vector<double> at;
    std::vector<uint8_t> voiced;
    double max_period = 0.0;

    double left_width(std::size_t k) const {
        return k == 0 ? right_width(k) : std::min(at[k] - at[k - 1], max_period);
    }
    double right_width(std::size_t k) const {
        return k + 1 == at.size() ? max_period : std::min(at[k + 1] - at[k], max_period);
    }
};

inline Marks render_marks(const Planar& input, const PitchMarks& marks, uint32_t rate) {
    const std::size_t length = input[0].size();
    std::vector<float> mono(length, 0.0f);
    for (const std::vector<float>& ch : input) {
        for (std::size_t i = 0; i < length; ++i) mono[i] += ch[i];
    }
    Marks m;
    m.max_period = double(rate) / kLowestHz;
    const std::vector<double> refined = refine_marks(mono, marks, m.max_period);
    if (marks.positions.empty() || marks.positions[0] > 0) {
        m.at.push_back(0.0);
        m.voiced.push_back(0);
    }
    for (std::size_t k = 0; k < refined.size(); ++k) {
        // The refinement moves a mark by a few samples at most; it never
        // reorders them, but the ends of the audio are kept clear.
        const double at = std::min(std::max(refined[k], m.at.empty() ? 0.0 : m.at.back() + 0.5), double(length) - 0.5);
        if (!m.at.empty() && at <= m.at.back()) continue;
        m.at.push_back(at);
        m.voiced.push_back(marks.voiced[k]);
    }
    m.at.push_back(double(length));
    m.voiced.push_back(0);
    return m;
}

class Layout {
public:
    Layout(const Marks& marks, const RenderCurves& curves, const Zones& zones)
        : m_(marks), pitch_(curves.pitch_ratio, curves.hop), formant_(curves.formant_ratio, curves.hop), zones_(zones) {}

    std::vector<Grain> lay() {
        for (std::size_t k = 0; k < m_.at.size();) {
            if (!m_.voiced[k]) {
                push_locked(k);
                ++k;
                continue;
            }
            std::size_t last = k;
            while (last + 1 < m_.at.size() && m_.voiced[last + 1] && m_.at[last + 1] - m_.at[last] <= m_.max_period) {
                ++last;
            }
            lay_voiced_run(k, last);
            k = last + 1;
        }
        clamp_windows();
        return std::move(grains_);
    }

private:
    void push_locked(std::size_t k) {
        Grain g;
        g.centre = g.source = m_.at[k];
        double ratio = 1.0;
        if (m_.voiced[k]) {
            ratio = pitch_.at(g.centre);
            g.formant = formant_.at(g.centre);
        }
        g.plain = ratio == 1.0 && g.formant == 1.0;
        g.amp = g.plain ? 1.0 : 1.0 / std::sqrt(g.formant * ratio);
        g.left = m_.left_width(k);
        g.right = m_.right_width(k);
        grains_.push_back(g);
    }

    void lay_voiced_run(std::size_t first, std::size_t last) {
        push_locked(first);
        for (std::size_t i = first; i < last;) {
            if (pitch_.unit(m_.at[i], m_.at[i + 1])) {
                push_locked(++i);
                continue;
            }
            std::size_t j = i + 1;
            while (j < last && !pitch_.unit(m_.at[j], m_.at[j + 1])) ++j;
            const bool lands = j < last;
            lay_drift(i, j, last, lands);
            if (lands) push_locked(j);
            i = j;
        }
    }

    // The synthesis marks strictly between analysis marks `from` and `to`,
    // where the pitch curve is not 1. `lands`: `to` is a mark the synthesis
    // must arrive on. Otherwise `to` is the run's last mark and the stretch
    // runs on to the next (unvoiced) mark.
    void lay_drift(std::size_t from, std::size_t to, std::size_t run_last, bool lands) {
        const double last_period = m_.at[run_last] - m_.at[run_last - 1];
        const double cycles = double(to - from);
        // Past the run's last mark the source phase runs on at its last period.
        const double limit = std::max(m_.at[run_last], std::min(m_.at[run_last + 1], zones_.end_of(m_.at[run_last])));
        const double span = lands ? cycles : cycles + (limit - m_.at[run_last]) / last_period;
        const auto time_of = [&](double u) {
            if (u >= cycles && !lands) return m_.at[run_last] + (u - cycles) * last_period;
            const std::size_t i = std::min(std::size_t(u), to - from - 1);
            return m_.at[from + i] + (u - double(i)) * (m_.at[from + i + 1] - m_.at[from + i]);
        };
        const auto taper = [&](double u) {
            if (!lands) return 0.0;
            const double edge = std::min(u, cycles - u) / std::min(kLandingTaper * cycles, kLandingTaperCycles);
            return edge >= 1.0 ? 1.0 : 0.5 - 0.5 * std::cos(kPi * std::max(0.0, edge));
        };

        const std::size_t steps = std::max<std::size_t>(1, std::size_t(std::ceil(span * kPhaseSteps)));
        const double du = span / double(steps);
        std::vector<double> plain(steps + 1, 0.0), tapered(steps + 1, 0.0);
        double r0 = pitch_.at(time_of(0.0)), w0 = taper(0.0);
        for (std::size_t i = 1; i <= steps; ++i) {
            const double u = double(i) * du;
            const double r1 = pitch_.at(time_of(u)), w1 = taper(u);
            plain[i] = plain[i - 1] + 0.5 * (r0 + r1) * du;
            tapered[i] = tapered[i - 1] + 0.5 * (r0 * w0 + r1 * w1) * du;
            r0 = r1, w0 = w1;
        }
        // The landing: a whole number of synthesis cycles, the nearest.
        double offset = 0.0;
        long count = 0;
        if (lands) {
            count = std::max(1L, std::lround(plain[steps]));
            if (tapered[steps] > 0.0) offset = (double(count) - plain[steps]) / tapered[steps];
        }
        const auto phase = [&](std::size_t i) { return plain[i] + offset * tapered[i]; };

        std::size_t i = 0;
        for (long n = 1; lands ? n < count : true; ++n) {
            while (i < steps && phase(i + 1) < double(n)) ++i;
            if (i >= steps) break;
            const double rise = phase(i + 1) - phase(i);
            if (!(rise > 0.0)) break;
            const double u = (double(i) + (double(n) - phase(i)) / rise) * du;
            const double at = time_of(u);
            const double ratio = pitch_.at(at) * (1.0 + offset * taper(u));
            if (!lands && at > limit - 0.5 * last_period / ratio) break;
            // The grain of the nearest analysis mark in time.
            std::size_t k = std::min(from + std::size_t(u), run_last);
            if (k < run_last && m_.at[k + 1] - at < at - m_.at[k]) ++k;
            Grain g;
            g.centre = at;
            g.source = m_.at[k];
            g.formant = formant_.at(at);
            g.amp = 1.0 / std::sqrt(g.formant * ratio);
            g.left = m_.left_width(k);
            g.right = m_.right_width(k);
            grains_.push_back(g);
        }
    }

    // No changed grain past a plain mark, none out of the edited frames.
    void clamp_windows() {
        double wall = -1.0;
        for (Grain& g : grains_) {
            if (g.plain) {
                wall = g.centre;
                continue;
            }
            double from = 0.0, to = 0.0;
            if (zones_.around(g.centre, from, to)) {
                g.left = std::min(g.left, g.centre - from);
                g.right = std::min(g.right, to - g.centre);
            }
            if (wall >= 0.0) g.left = std::min(g.left, g.centre - wall);
        }
        wall = -1.0;
        for (std::size_t i = grains_.size(); i-- > 0;) {
            Grain& g = grains_[i];
            if (g.plain) {
                wall = g.centre;
            } else if (wall >= 0.0) {
                g.right = std::min(g.right, wall - g.centre);
            }
        }
    }

    const Marks& m_;
    Curve pitch_;
    Curve formant_;
    const Zones& zones_;
    std::vector<Grain> grains_;
};

}  // namespace sonora::pitch::psola
