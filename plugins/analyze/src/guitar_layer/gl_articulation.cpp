// SPDX-License-Identifier: GPL-3.0-or-later
#include "gl_articulation.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::guitar_layer {

namespace {

constexpr double kEndDropDb = 20.0;
constexpr double kAttackS = 0.025;
constexpr double kPeakSearchS = 0.1;
constexpr double kHoldS = 0.03;        // no end before this
constexpr double kPalmWindowS = 0.08;
constexpr double kPalmDropDb = 4.0;
constexpr double kPalmDarkDropDb = 2.5;
constexpr double kPalmDarkerDb = 3.0;
constexpr double kHighHz = 2000.0;

std::int64_t frames(double s, double rate) { return static_cast<std::int64_t>(std::lround(s * rate)); }

double peak_db(const Envelope& env, std::int64_t from, std::int64_t to) {
    double p = -200.0;
    for (std::int64_t f = from; f <= to; f += std::int64_t(env.hop)) p = std::max(p, env.at(f));
    return p;
}

}  // namespace

std::int64_t note_end(const Envelope& env, double rate, std::int64_t onset, std::int64_t next_onset) {
    const std::int64_t hop = std::int64_t(env.hop);
    const double peak = peak_db(env, onset, std::min(next_onset - 1, onset + frames(kPeakSearchS, rate)));
    for (std::int64_t f = onset + frames(kHoldS, rate); f < next_onset; f += hop)
        if (env.at(f) < peak - kEndDropDb) return std::max(onset + 1, f);
    return next_onset;
}

double attack_drop_db(const Envelope& env, double rate, std::int64_t onset, std::int64_t end) {
    const std::int64_t window = frames(kPalmWindowS, rate);
    const std::int64_t at = std::min(onset + window, end - frames(0.005, rate));
    if (at <= onset + frames(kAttackS, rate)) return 0.0;
    const double peak = peak_db(env, onset, onset + frames(kAttackS, rate));
    const double drop = peak - env.at(at);
    return drop * double(window) / double(at - onset);
}

double high_ratio_db(const Spectrum& s) {
    if (s.mag.empty()) return -200.0;
    double hi = 0.0, all = 0.0;
    // mag is a square root: its square is the magnitude, squared again the power.
    for (std::size_t k = 1; k < s.mag.size(); ++k) {
        const double p = s.mag[k] * s.mag[k] * s.mag[k] * s.mag[k];
        all += p;
        if (double(k) * s.bin_hz >= kHighHz) hi += p;
    }
    return all > 0.0 && hi > 0.0 ? 10.0 * std::log10(hi / all) : -200.0;
}

bool is_palm_mute(double drop_db, double high_db, double median_high_db) {
    if (drop_db >= kPalmDropDb) return true;
    return drop_db >= kPalmDarkDropDb && high_db < median_high_db - kPalmDarkerDb;
}

}  // namespace sonora::analyze::guitar_layer
