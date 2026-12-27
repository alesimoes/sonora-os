// SPDX-License-Identifier: GPL-3.0-or-later
#include "stereo_lock_layout.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstdio>

namespace sonora::ui {
namespace {

constexpr double kRatio = kStereoLockMaxHz / kStereoLockMinHz;  // 450
constexpr double kSixthOctave = 1.122462048309373;               // 2^(1/6)

std::string format(const char* fmt, double a) {
    char buf[48];
    std::snprintf(buf, sizeof buf, fmt, a);
    return buf;
}
std::string format2(const char* fmt, double a, double b) {
    char buf[64];
    std::snprintf(buf, sizeof buf, fmt, a, b);
    return buf;
}

std::string signed_db(double v) { return format("%+.1f", std::fabs(v) < 0.05 ? 0.0 : v); }

}  // namespace

const char* stereo_lock_curve_id(int which) {
    static const char* const ids[kStereoLockCurves] = {"balance", "correlation", "width", "reduction"};
    return ids[which < 0 ? 0 : which >= kStereoLockCurves ? kStereoLockCurves - 1 : which];
}

const std::vector<std::string>& stereo_lock_band_fields() {
    static const std::vector<std::string> fields = {
        "balance", "max", "target", "amount", "bal_depth", "depth", "range", "attack",
        "release", "solo", "comp", "comp_thr", "comp_ratio", "comp_att", "comp_rel", "comp_gain"};
    return fields;
}

std::string stereo_lock_band_key(int band, const char* what) { return "b" + std::to_string(band + 1) + "_" + what; }
std::string stereo_lock_xover_key(int marker) { return "x" + std::to_string(marker + 1); }

const std::vector<std::string>& stereo_lock_keys() {
    static const std::vector<std::string> keys = [] {
        std::vector<std::string> k = {"mix", "output", "threshold", "window", "attack", "release",
                                      "law", "strength", "monitor"};
        for (int m = 0; m < kStereoLockBands - 1; ++m) k.push_back(stereo_lock_xover_key(m));
        for (int b = 0; b < kStereoLockBands; ++b)
            for (const std::string& what : stereo_lock_band_fields()) k.push_back(stereo_lock_band_key(b, what.c_str()));
        return k;
    }();
    return keys;
}

double stereo_lock_converted_attack(double old_position) {
    const double ms = 5.0 * std::pow(100.0, std::clamp(old_position, 0.0, 1.0));
    return std::clamp(std::log(ms / 10.0) / std::log(500.0), 0.0, 1.0);
}
double stereo_lock_converted_release(double old_position) {
    return std::clamp(old_position, 0.0, 1.0) * std::log(100.0) / std::log(200.0);
}
double stereo_lock_converted_range(double amount_position) {
    const double least = 1.0 - std::clamp(amount_position, 0.0, 1.0);
    return least <= 0.0 ? 1.0 : std::clamp(-20.0 * std::log10(least) / 18.0, 0.0, 1.0);
}

double stereo_lock_hz_of_position(double position) {
    return kStereoLockMinHz * std::pow(kRatio, std::clamp(position, 0.0, 1.0));
}

double stereo_lock_position_of_hz(double hz) {
    return std::clamp(std::log(std::max(hz, kStereoLockMinHz) / kStereoLockMinHz) / std::log(kRatio), 0.0, 1.0);
}

double stereo_lock_marker_hz(double wanted_hz, double lower_neighbour_hz, double upper_neighbour_hz) {
    const double lo = std::max(kStereoLockMinHz, lower_neighbour_hz > 0 ? lower_neighbour_hz * kSixthOctave : 0.0);
    const double hi = std::min(kStereoLockMaxHz, upper_neighbour_hz > 0 ? upper_neighbour_hz / kSixthOctave : kStereoLockMaxHz);
    // A crowded gap (lo > hi) leaves the marker where the neighbours' middle is.
    if (lo > hi) return std::round(std::sqrt(lo * hi));
    return std::round(std::clamp(wanted_hz, lo, hi));
}

std::string stereo_lock_hz_text(double hz) {
    return hz < 1000.0 ? format("%.0f Hz", hz) : format("%.2f kHz", hz / 1000.0);
}

std::string stereo_lock_range_text(double low_hz, double high_hz) {
    if (high_hz < 1000.0) return format2("%.0f-%.0f Hz", low_hz, high_hz);
    if (low_hz >= 1000.0) return format2("%.3g-%.3g kHz", low_hz / 1000.0, high_hz / 1000.0);
    return format2("%.0f Hz-%.3g kHz", low_hz, high_hz / 1000.0);
}

bool stereo_lock_has_reading(double v) { return std::isfinite(v) && v > 0.5 * kStereoLockNoReading; }

double stereo_lock_balance_fraction(double db) {
    return stereo_lock_has_reading(db) ? std::clamp(db / kStereoLockBalanceSpanDb, -1.0, 1.0)
                                     : std::numeric_limits<double>::quiet_NaN();
}
double stereo_lock_corr_fraction(double rho) {
    return stereo_lock_has_reading(rho) ? std::clamp(rho, -1.0, 1.0) : std::numeric_limits<double>::quiet_NaN();
}

double stereo_lock_width_fraction(double db) {
    return stereo_lock_has_reading(db)
               ? std::clamp((db - kStereoLockWidthMinDb) / (kStereoLockWidthMaxDb - kStereoLockWidthMinDb), 0.0, 1.0)
               : std::numeric_limits<double>::quiet_NaN();
}
double stereo_lock_reduction_fraction(double db) {
    return stereo_lock_has_reading(db) ? std::clamp(db / kStereoLockReductionSpanDb, 0.0, 1.0)
                                       : std::numeric_limits<double>::quiet_NaN();
}

std::string stereo_lock_balance_text(double in, double out, bool show_out) {
    if (!stereo_lock_has_reading(in)) return "--";
    std::string t = "in " + signed_db(in);
    if (show_out && stereo_lock_has_reading(out)) t += "  out " + signed_db(out);
    return t;
}

std::string stereo_lock_corr_text(double in, double out, bool show_out) {
    if (!stereo_lock_has_reading(in)) return "--";
    std::string t = format("in %.2f", in);
    if (show_out && stereo_lock_has_reading(out)) t += format("  out %.2f", out);
    return t;
}

std::string stereo_lock_width_text(double in, double out, bool show_out) {
    return stereo_lock_balance_text(in, out, show_out);
}

std::string stereo_lock_reduction_text(double mid, double side) {
    if (!stereo_lock_has_reading(mid) || !stereo_lock_has_reading(side)) return "--";
    return format2("M -%.1f  S -%.1f", std::max(mid, 0.0), std::max(side, 0.0));
}

double stereo_lock_smooth(double shown, double target, double dt_ms) {
    if (!stereo_lock_has_reading(target)) return std::numeric_limits<double>::quiet_NaN();
    if (!stereo_lock_has_reading(shown)) return target;
    const double alpha = 1.0 - std::exp(-std::max(dt_ms, 0.0) / kStereoLockSmoothMs);
    return shown + (target - shown) * alpha;
}

}  // namespace sonora::ui
