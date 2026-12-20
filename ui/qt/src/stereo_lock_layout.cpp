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
    static const char* const ids[kStereoLockCurves] = {"balance_in", "balance_out", "corr_in", "corr_out"};
    return ids[which < 0 ? 0 : which >= kStereoLockCurves ? kStereoLockCurves - 1 : which];
}

std::string stereo_lock_band_key(int band, const char* what) { return "b" + std::to_string(band + 1) + "_" + what; }
std::string stereo_lock_xover_key(int marker) { return "x" + std::to_string(marker + 1); }

const std::vector<std::string>& stereo_lock_keys() {
    static const std::vector<std::string> keys = [] {
        std::vector<std::string> k = {"mix", "output", "threshold", "window", "attack", "release"};
        for (int m = 0; m < kStereoLockBands - 1; ++m) k.push_back(stereo_lock_xover_key(m));
        for (int b = 0; b < kStereoLockBands; ++b)
            for (const char* what : {"balance", "max", "target", "amount"}) k.push_back(stereo_lock_band_key(b, what));
        return k;
    }();
    return keys;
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

double stereo_lock_smooth(double shown, double target, double dt_ms) {
    if (!stereo_lock_has_reading(target)) return std::numeric_limits<double>::quiet_NaN();
    if (!stereo_lock_has_reading(shown)) return target;
    const double alpha = 1.0 - std::exp(-std::max(dt_ms, 0.0) / kStereoLockSmoothMs);
    return shown + (target - shown) * alpha;
}

}  // namespace sonora::ui
