// SPDX-License-Identifier: GPL-3.0-or-later
//
// Synthetic guitar buses and references for the Guitar Rebuild tests (ADR-0379,
// plan §7): seeded noise with known spectra, built in the test, nothing
// recorded. A "bus" is a common (mid) part and a side part above 400 Hz at a
// chosen level, so its lows are mono as a real double-tracked bus's are.
#pragma once

#include <cmath>
#include <functional>
#include <vector>

#include "gr_audio.h"
#include "mixbalance_synth.h"
#include "sonora/spectral_match/filter_design.h"

namespace sonora::analyze::test {

using guitar_rebuild::StereoBuffer;

inline StereoBuffer bus_from(const std::vector<Part>& parts, double rms, double seconds, std::uint64_t seed,
                             double side_db = -6.0, double tilt_db_oct = 3.0) {
    const MonoBuffer m = part_noise(parts, rms, seconds, seed, tilt_db_oct);
    std::vector<Part> side_parts;
    for (Part p : parts) {
        if (p.hi_hz <= 400.0) continue;
        p.lo_hz = std::max(p.lo_hz, 400.0);
        side_parts.push_back(p);
    }
    const MonoBuffer s = part_noise(side_parts, rms * std::pow(10.0, side_db / 20.0), seconds, seed + 100, tilt_db_oct);
    StereoBuffer out;
    out.rate = kSynthRate;
    out.l.resize(m.samples.size());
    out.r.resize(m.samples.size());
    for (std::size_t i = 0; i < m.samples.size(); ++i) {
        out.l[i] = m.samples[i] + s.samples[i];
        out.r[i] = m.samples[i] - s.samples[i];
    }
    return out;
}

inline StereoBuffer mono_bus(const std::vector<Part>& parts, double rms, double seconds, std::uint64_t seed) {
    return bus_from(parts, rms, seconds, seed, -200.0);
}

// A smooth bump in dB: `peak_db` at f0, `width_oct` standard deviation in octaves.
inline double bump_db(double hz, double f0, double width_oct, double peak_db) {
    const double x = std::log2(hz / f0) / width_oct;
    return peak_db * std::exp(-0.5 * x * x);
}

// The signal through a smooth magnitude shape (minimum phase), so a fixture's
// spectrum has no edges a real guitar would not have.
inline StereoBuffer shaped(const StereoBuffer& in, const std::function<double(double)>& db_at_hz) {
    sonora::spectral_match::GainCurve g = sonora::spectral_match::flat_curve(in.rate);
    for (std::size_t k = 1; k < g.gain_db.size(); ++k)
        g.gain_db[k] = static_cast<float>(std::min(12.0, std::max(-24.0, db_at_hz(double(k) * g.bin_hz()))));
    std::vector<float> ir;
    std::string err;
    StereoBuffer out;
    out.rate = in.rate;
    if (!sonora::spectral_match::design_filter(g, sonora::spectral_match::Phase::Minimum, ir, err)) return in;
    sonora::spectral_match::apply_filter(in.l, ir, sonora::spectral_match::Phase::Minimum, out.l, err);
    sonora::spectral_match::apply_filter(in.r, ir, sonora::spectral_match::Phase::Minimum, out.r, err);
    return out;
}

}  // namespace sonora::analyze::test
