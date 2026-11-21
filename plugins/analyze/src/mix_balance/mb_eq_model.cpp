// SPDX-License-Identifier: GPL-3.0-or-later
#include "mb_eq_model.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "mb_spectrogram.h"

namespace sonora::analyze::mixbalance {
namespace {

double mag_db(double power_ratio) { return 10.0 * std::log10(std::max(power_ratio, 1e-30)); }

// |H|^2 of the analog peaking prototype at x = f / f0.
double bell_db(const Bell& b, double hz) {
    if (b.gain_db == 0.0) return 0.0;
    const double a = std::pow(10.0, b.gain_db / 40.0);
    const double x = hz / b.freq;
    const double re = 1.0 - x * x;
    const double num = re * re + (x * a / b.q) * (x * a / b.q);
    const double den = re * re + (x / (a * b.q)) * (x / (a * b.q));
    return mag_db(num / den);
}

constexpr double kShelfQ = 0.7071;  // the native eq's default shelf Q

double low_shelf_db(double gain_db, double f0, double hz) {
    if (gain_db == 0.0) return 0.0;
    const double a = std::pow(10.0, gain_db / 40.0);
    const double x = hz / f0, x2 = x * x, c = x * std::sqrt(a) / kShelfQ;
    const double num = (a - x2) * (a - x2) + c * c;
    const double den = (1.0 - a * x2) * (1.0 - a * x2) + c * c;
    return mag_db(a * a * num / den);
}

double high_shelf_db(double gain_db, double f0, double hz) {
    if (gain_db == 0.0) return 0.0;
    const double a = std::pow(10.0, gain_db / 40.0);
    const double x = hz / f0, x2 = x * x, c = x * std::sqrt(a) / kShelfQ;
    const double num = (1.0 - a * x2) * (1.0 - a * x2) + c * c;
    const double den = (a - x2) * (a - x2) + c * c;
    return mag_db(a * a * num / den);
}

// Second-order Butterworth, 12 dB/oct: the native eq's default slope.
double hpf_db(double f0, double hz) {
    const double x4 = std::pow(hz / f0, 4.0);
    return mag_db(x4 / (1.0 + x4));
}

double round_to(double v, double step) { return std::round(v / step) * step; }

void add(ProposalStep& s, const std::string& id, double v) { s.params.push_back({id, v}); }

}  // namespace

double eq_response_db(const EqSettings& s, double hz) {
    double db = 0.0;
    for (int i = 0; i < s.n_bells; ++i) db += bell_db(s.bells[std::size_t(i)], hz);
    if (s.low_shelf) db += low_shelf_db(s.low_gain_db, s.low_freq, hz);
    if (s.high_shelf) db += high_shelf_db(s.high_gain_db, s.high_freq, hz);
    if (s.hpf) db += hpf_db(s.hpf_freq, hz);
    return db;
}

std::array<double, kMaskingBands> eq_gain_at_erb_db(const EqSettings& s) {
    std::array<double, kMaskingBands> g{};
    for (int k = 0; k < kMaskingBands; ++k) g[std::size_t(k)] = eq_response_db(s, erb_band_centre_hz(k));
    return g;
}

double eq_deepest_cut_db(const EqSettings& s) {
    double worst = 0.0;
    for (int i = 0; i <= 80; ++i) worst = std::min(worst, eq_response_db(s, 20.0 * std::pow(1000.0, double(i) / 80.0)));
    return worst;
}

void round_eq(EqSettings& s) {
    for (int i = 0; i < s.n_bells; ++i) {
        Bell& b = s.bells[std::size_t(i)];
        b.gain_db = round_to(b.gain_db, 0.1);
        b.freq = std::round(b.freq);
        b.q = round_to(b.q, 0.01);
    }
    s.low_gain_db = round_to(s.low_gain_db, 0.1);
    s.low_freq = std::round(s.low_freq);
    s.high_gain_db = round_to(s.high_gain_db, 0.1);
    s.high_freq = std::round(s.high_freq);
    s.hpf_freq = std::round(s.hpf_freq);
    s.output_db = round_to(s.output_db, 0.1);
}

ProposalStep eq_step(const EqSettings& s) {
    ProposalStep st;
    st.plugin_id = "eq";
    if (s.hpf) {
        add(st, "hpf_on", 1.0);
        add(st, "hpf_freq", s.hpf_freq);
    }
    if (s.low_shelf) {
        add(st, "low_shelf_freq", s.low_freq);
        add(st, "low_shelf_gain", s.low_gain_db);
    }
    for (int i = 0; i < s.n_bells; ++i) {
        const std::string n = "bell" + std::to_string(i + 1);
        add(st, n + "_freq", s.bells[std::size_t(i)].freq);
        add(st, n + "_gain", s.bells[std::size_t(i)].gain_db);
        add(st, n + "_q", s.bells[std::size_t(i)].q);
    }
    if (s.high_shelf) {
        add(st, "high_shelf_freq", s.high_freq);
        add(st, "high_shelf_gain", s.high_gain_db);
    }
    if (s.output_db != 0.0) add(st, "output", s.output_db);
    return st;
}

double comp_gain_reduction_db(double level_db, const BandComp& c) {
    if (!(c.ratio > 1.0)) return 0.0;
    const double slope = 1.0 - 1.0 / c.ratio;
    const double over = level_db - c.threshold_db;
    const double w = kMultibandKneeDb;
    if (2.0 * over < -w) return 0.0;
    if (2.0 * std::fabs(over) <= w) return slope * (over + w / 2.0) * (over + w / 2.0) / (2.0 * w);
    return slope * over;
}

void round_multiband(MultibandSettings& s) {
    for (auto& b : s.band) {
        b.threshold_db = round_to(std::min(0.0, std::max(-60.0, b.threshold_db)), 0.1);
        b.ratio = round_to(std::min(2.5, std::max(1.0, b.ratio)), 0.1);
    }
}

ProposalStep multiband_step(const MultibandSettings& s) {
    ProposalStep st;
    st.plugin_id = "multiband";
    add(st, "x1", kMultibandCrossoverHz[0]);
    add(st, "x2", kMultibandCrossoverHz[1]);
    add(st, "x3", kMultibandCrossoverHz[2]);
    for (std::size_t i = 0; i < 4; ++i) {
        const std::string n = "b" + std::to_string(i + 1);
        const BandComp& b = s.band[i];
        // A band left alone is ratio 1 (the descriptor's default would compress).
        add(st, n + "_threshold", b.ratio > 1.0 ? b.threshold_db : 0.0);
        add(st, n + "_ratio", b.ratio > 1.0 ? b.ratio : 1.0);
        add(st, n + "_attack", s.attack_ms);
        add(st, n + "_release", s.release_ms);
        add(st, n + "_makeup", 0.0);
    }
    return st;
}

}  // namespace sonora::analyze::mixbalance
