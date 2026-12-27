// SPDX-License-Identifier: GPL-3.0-or-later
#include "band_text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace sonora::ui {

namespace {

struct Edge {
    std::string number;
    const char* unit;
};

Edge edge(double hz) {
    char buf[32];
    if (hz < 999.5) {
        std::snprintf(buf, sizeof buf, "%.0f", hz);
        return {buf, "Hz"};
    }
    const double k = hz / 1000.0;
    std::snprintf(buf, sizeof buf, k < 9.95 ? "%.1f" : "%.0f", k);
    return {buf, "kHz"};
}

}  // namespace

std::string band_hz_text(double hz) {
    const Edge e = edge(hz);
    return e.number + " " + e.unit;
}

std::string band_span_text(double lo, double hi) {
    const Edge a = edge(lo), b = edge(hi);
    const bool same = std::string(a.unit) == b.unit;
    return a.number + (same ? "" : std::string(" ") + a.unit) + "-" + b.number + " " + b.unit;
}

bool parse_band_hz(const std::string& text, double& hz) {
    std::string s;
    for (char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) != 0) continue;
        s += c == ',' ? '.' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    double scale = 1.0;
    if (s.size() >= 2 && s.compare(s.size() - 2, 2, "hz") == 0) s.resize(s.size() - 2);
    if (!s.empty() && s.back() == 'k') {
        scale = 1000.0;
        s.pop_back();
    }
    if (s.empty()) return false;
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (end != s.c_str() + s.size() || !std::isfinite(v) || !(v > 0.0)) return false;
    hz = v * scale;
    return true;
}

int band_colour_slot(int band, int count) {
    if (count <= 1 || band <= 0) return 0;
    if (band >= count - 1) return 3;
    return count == 3 ? 1 : std::min(band, 2);
}

HzRange crossover_limits(const std::vector<double>& now, const std::vector<HzRange>& own, std::size_t i) {
    HzRange r = own[i];
    if (i > 0) r.lo = std::max(r.lo, now[i - 1] * kBandMinRatio);
    if (i + 1 < now.size()) r.hi = std::min(r.hi, now[i + 1] / kBandMinRatio);
    if (r.lo > r.hi) return {now[i], now[i]};
    return r;
}

std::vector<double> ordered_crossovers(std::vector<double> hz) {
    constexpr double kPluginRatio = 1.2599210498948732;  // 2^(1/3), exactly the plug-in's
    for (std::size_t i = 1; i < hz.size(); ++i) hz[i] = std::max(hz[i], hz[i - 1] * kPluginRatio);
    return hz;
}

double clamp_crossover(const std::vector<double>& now, const std::vector<HzRange>& own, std::size_t i, double hz) {
    const HzRange r = crossover_limits(now, own, i);
    return std::clamp(hz, r.lo, r.hi);
}

}  // namespace sonora::ui
