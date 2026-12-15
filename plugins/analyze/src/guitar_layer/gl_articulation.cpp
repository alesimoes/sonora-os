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
// A string ringing with T60 drops 60 / T60 dB per second, 4.8 / T60 dB in
// the 80 ms window. An open string rings 1.5 s or more (3.2 dB), a palm-
// muted one about 0.25 s (19 dB), and the synth damps it 5x (gl_synth). The
// boundary is T60 = 0.5 s, 9.6 dB: on the saturated fixture open notes
// measured 1.5-7.3 dB (the attack's own fall adds to the decay) and
// palm-muted ones 12.6-16.2 dB. Brightness was dropped from the rule: after
// the saturator palm-muted notes were no darker than open ones (above 2 kHz
// -2.8..-6.6 dB against -2.1..-11.0 dB) and it only added false palms.
constexpr double kPalmMaxT60S = 0.5;
constexpr double kPalmDropDb = 60.0 * kPalmWindowS / kPalmMaxT60S;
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

bool is_palm_mute(double drop_db) { return drop_db >= kPalmDropDb; }

}  // namespace sonora::analyze::guitar_layer
