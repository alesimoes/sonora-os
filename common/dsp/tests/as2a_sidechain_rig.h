// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared by the AS-2A side chain's suites: a stand-in audio path (the
// nominal 68k / 68k / 10k divider of As2aSideChain::node_a_per_input) closed
// around the side chain one sample at a time, the way the plugin runs it:
// sample i's cell resistance is what sample i + 1's divider sees.
#pragma once

#include <cmath>
#include <cstdint>

#include "sonora/dsp/as2a_sidechain.h"
#include "sonora/dsp/math.h"

namespace as2a_rig {

using sonora::dsp::As2aSideChain;
using sonora::dsp::As2aSideChainConfig;

// Volts at the divider's input for a level in dBu: the 0 dBFS = +12 dBu
// calibration is not needed here, only the 2:1 input transformer's half.
inline double peak_volts(double dbu) { return 0.7746 * std::pow(10.0, dbu / 20.0) * std::sqrt(2.0) * 0.5; }

// Deterministic noise, uniform in [-1, 1): no <random>, so every compiler
// and standard library gives the same bits (the golden suites' rule).
class Noise {
public:
    explicit Noise(std::uint32_t seed = 12345u) : s_(seed) {}
    double next() {
        s_ = s_ * 1664525u + 1013904223u;
        return static_cast<double>(s_ >> 8) * (2.0 / 16777216.0) - 1.0;
    }

private:
    std::uint32_t s_;
};

class Rig {
public:
    Rig(double fs, double position, bool hp150, bool limit_closed, const As2aSideChainConfig& cfg = {})
        : fs_(fs), closed_(limit_closed) {
        sc_.prepare(fs, 512, cfg);
        sc_.set_peak_reduction(static_cast<float>(position));
        sc_.set_hp_150(hp150);
        sc_.set_limit_closed(limit_closed);
        sc_.reset();  // snaps the smoothed pot to the control
        dark_ = 1.0 / cfg.cell.dark_conductance;
        ohms_ = static_cast<float>(dark_);
    }

    // One sample of input volts; returns the gain reduction in dB.
    double step(double vin) {
        float a = static_cast<float>(vin * As2aSideChain::node_a_per_input(ohms_, closed_));
        float gr = 0.0f;
        sc_.process(&a, &ohms_, 1, &gr, nullptr);
        return gr;
    }

    // A sine of peak vpk, frequency f, for `seconds`; returns the mean
    // reduction over the last `tail` seconds.
    double tone(double f, double vpk, double seconds, double tail = 0.1) {
        const long n = static_cast<long>(seconds * fs_);
        const long from = n - static_cast<long>(tail * fs_);
        double sum = 0.0;
        long cnt = 0;
        for (long i = 0; i < n; ++i, ++t_) {
            const double g = step(vpk * std::sin(sonora::dsp::kTwoPi * f * static_cast<double>(t_) / fs_));
            if (i >= from) { sum += g; ++cnt; }
        }
        return cnt > 0 ? sum / static_cast<double>(cnt) : 0.0;
    }

    // Silence in; the seconds until the reduction first falls to
    // `fraction` of `start_db` (0 if it already has, -1 if not in max_s).
    double seconds_to_fraction(double start_db, double fraction, double max_s) {
        const long n = static_cast<long>(max_s * fs_);
        for (long i = 0; i < n; ++i) {
            if (step(0.0) <= start_db * fraction) return static_cast<double>(i + 1) / fs_;
        }
        return -1.0;
    }

    double seconds_to_db(double target_db, double vpk, double f, double max_s) {
        const long n = static_cast<long>(max_s * fs_);
        for (long i = 0; i < n; ++i, ++t_) {
            if (step(vpk * std::sin(sonora::dsp::kTwoPi * f * static_cast<double>(t_) / fs_)) >= target_db)
                return static_cast<double>(i + 1) / fs_;
        }
        return -1.0;
    }

    double current_db() const {
        return As2aSideChain::divider_gain_db(ohms_, dark_, closed_);
    }
    As2aSideChain& chain() { return sc_; }

private:
    double fs_, dark_ = 5.0e6;
    bool closed_;
    As2aSideChain sc_;
    float ohms_ = 5.0e6f;
    long t_ = 0;
};

}  // namespace as2a_rig
