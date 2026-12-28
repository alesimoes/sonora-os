// SPDX-License-Identifier: GPL-3.0-or-later
#include "trim_text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sonora::ui {

namespace {

std::string fixed1(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f", v);
    return buf;
}

std::string hz_text(double hz) {
    char buf[32];
    if (hz >= 1000.0) std::snprintf(buf, sizeof buf, "%.1f kHz", hz / 1000.0);
    else std::snprintf(buf, sizeof buf, "%.0f Hz", hz);
    return buf;
}

}  // namespace

void TrimSatHistory::push(const std::vector<float>& applied, double range_db) {
    std::uint32_t mask = 0;
    if (range_db > 0.0) {
        const std::size_t n = applied.size() < 32 ? applied.size() : 32;
        for (std::size_t i = 0; i < n; ++i)
            if (std::isfinite(applied[i]) && std::fabs(static_cast<double>(applied[i])) >= range_db - kTrimPinMargin)
                mask |= std::uint32_t{1} << i;
    }
    frames_[next_] = mask;
    next_ = (next_ + 1) % kTrimHistoryFrames;
    if (count_ < kTrimHistoryFrames) ++count_;
}

void TrimSatHistory::reset() {
    for (auto& f : frames_) f = 0;
    next_ = 0;
    count_ = 0;
}

bool TrimSatHistory::bar_sustained(std::size_t i) const {
    if (count_ < kTrimHistoryFrames || i >= 32) return false;
    std::size_t held = 0;
    for (std::uint32_t f : frames_)
        if ((f >> i) & 1u) ++held;
    return static_cast<double>(held) >= kTrimSustainShare * static_cast<double>(kTrimHistoryFrames);
}

std::size_t TrimSatHistory::sustained() const {
    std::size_t n = 0;
    for (std::size_t i = 0; i < 32; ++i)
        if (bar_sustained(i)) ++n;
    return n;
}

std::size_t trim_bars_at_range(const std::vector<float>& applied, double range_db, std::size_t bars) {
    if (!(range_db > 0.0)) return 0;
    const std::size_t n = std::min<std::size_t>({applied.size(), bars, 32});
    std::size_t held = 0;
    for (std::size_t i = 0; i < n; ++i)
        if (std::isfinite(applied[i]) && std::fabs(static_cast<double>(applied[i])) >= range_db - kTrimPinMargin) ++held;
    return held;
}

std::string trim_at_range_text(std::size_t count, std::size_t bars) {
    return "at range " + std::to_string(count) + "/" + std::to_string(bars);
}

std::string trim_db_text(double db) {
    std::string t = fixed1(db);
    if (t == "-0.0") t = "0.0";
    if (!t.empty() && t[0] != '-' && t != "0.0") t = "+" + t;
    return t + " dB";
}

std::string trim_warning_text(std::size_t sustained, std::size_t bars, bool can_raise, bool match) {
    const std::string range = match ? "Match range" : "Range";
    std::string t = "held at the " + range + ": " + std::to_string(sustained) + " of " + std::to_string(bars) + " bands";
    if (can_raise) t += ". Raise " + range + (match ? " or lower Match depth" : " or lower Depth");
    return t;
}

std::string trim_rms_text(double db) { return "trim " + fixed1(std::fabs(db)) + " dB"; }

std::string trim_ab_text(double db) {
    if (!(std::fabs(db) >= 0.05)) return std::string();
    return "A/B " + trim_db_text(db);
}

std::string trim_cover_text(double low_hz, double high_hz) {
    if (!(high_hz > 0.0)) return std::string();
    if (!(high_hz > low_hz))
        return "Wrong band: this reference shares less than an octave with the band being matched. Match stays flat. "
               "Choose another reference or another role";
    return "This reference covers only " + hz_text(low_hz) + " to " + hz_text(high_hz) +
           " of the band. Match works there and leaves the rest alone";
}

}  // namespace sonora::ui
