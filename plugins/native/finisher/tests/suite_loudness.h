// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Finisher suites' loudness and true-peak checks (ADR-0356 decisions 1
// and 2): the output keeps the input's BS.1770 integrated loudness within
// `level_match_lu` for every profile, and no true peak leaves over the
// ceiling by more than `guard_over_db`, read by the harness's 16x reference
// meter (dsp::reference_true_peak), which shares no code with the ceiling's
// own 4x detector.
#pragma once

#include <cmath>
#include <string>

#include "sonora/dsp/loudness.h"
#include "sonora/dsp/reference_peak.h"
#include "suite_common.h"

namespace sonora::native::suites::finisher_checks {

// Pink noise (P. Kellet's three-pole-per-decade filter, 1999, within 0.5 dB
// of -3 dB/octave from 10 Hz to 20 kHz), scaled to `dbfs_rms` per channel.
inline Chans pink(double seconds, double dbfs_rms, std::uint32_t seed) {
    const Chans white = measure::noise(kFs, 0.0, seconds, seed);
    Chans x = white;
    for (std::size_t c = 0; c < x.size(); ++c) {
        double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, sum2 = 0.0;
        for (std::size_t i = 0; i < x[c].size(); ++i) {
            const double w = white[c][i];
            b0 = 0.99886 * b0 + w * 0.0555179;
            b1 = 0.99332 * b1 + w * 0.0750759;
            b2 = 0.96900 * b2 + w * 0.1538520;
            b3 = 0.86650 * b3 + w * 0.3104856;
            b4 = 0.55000 * b4 + w * 0.5329522;
            b5 = -0.7616 * b5 - w * 0.0168980;
            const double v = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362;
            b6 = w * 0.115926;
            x[c][i] = static_cast<float>(v);
            sum2 += v * v;
        }
        const double k = std::pow(10.0, dbfs_rms / 20.0) / std::sqrt(sum2 / static_cast<double>(x[c].size()));
        for (float& v : x[c]) v = static_cast<float>(v * k);
    }
    return x;
}

// ITU-R BS.1770-4 integrated loudness (gated), through the library's meter.
inline double integrated_lufs(const Chans& x) {
    dsp::LoudnessMeter m;
    m.prepare(kFs, static_cast<std::uint32_t>(x.size()), nullptr, false);
    constexpr std::size_t kBlock = 480;
    for (std::size_t at = 0; at < x[0].size(); at += kBlock) {
        const float* ch[8];
        for (std::size_t c = 0; c < x.size(); ++c) ch[c] = x[c].data() + at;
        m.process(ch, static_cast<std::uint32_t>(std::min(kBlock, x[0].size() - at)));
    }
    return m.integrated_lufs();
}

// Largest true peak over the channels, dBTP, by the 16x reference.
inline double true_peak_dbtp(const Chans& y) {
    double worst = 0.0;
    for (const auto& ch : y) worst = std::fmax(worst, dsp::reference_true_peak(ch.data(), ch.size(), 0.5));
    return measure::to_db(worst);
}

inline Chans from(const Chans& x, std::size_t at) {
    Chans y(x.size());
    for (std::size_t c = 0; c < x.size(); ++c) y[c].assign(x[c].begin() + static_cast<std::ptrdiff_t>(at), x[c].end());
    return y;
}

// Every profile: |loudness out - loudness in|, with level match at its
// default (on).
//  - pink noise, the plan's corpus (the profiles' targets are re pink): the
//    whole run, integrated, from the first sample;
//  - white noise, far from every target, so the corrector works at its
//    limit and the chain loses several dB: the second half of the run. The
//    gain is slewed at 1 dB/s on purpose (a faster one is heard as
//    breathing), so the first seconds are the gain on its way; what is
//    held to the bar is where it ends up.
// The first profile's note carries the runs with level match off, so the log
// shows it is needed. Only a note (level_match() asserts it), so the other
// profiles do not pay two more renders each for it.
inline void loudness_in_out(Suite& s, const Config& base, const std::string& tag) {
    const double seconds = settle_seconds() + 4.0;
    const Chans pk = pink(seconds, -20.0, 41);
    const Chans wh = measure::noise(kFs, -12.0, seconds, 43);
    const double pk_in = integrated_lufs(pk);
    auto probe = s.make();
    const ParamInfo& profile = probe->descriptor().params[measure::param_index(*probe, "profile")];
    for (std::uint32_t i = 0; i < profile.choice_count; ++i) {
        Config on = base;
        on.push_back({"profile", static_cast<float>(i)});
        Config off = on;
        off.push_back({"level_match", 0.0f});
        const double d_pink = integrated_lufs(run(s, on, pk)) - pk_in;
        const std::size_t half = wh[0].size() / 2;
        const double d_white = integrated_lufs(from(run(s, on, wh), half)) - integrated_lufs(from(wh, half));
        std::string pink_note, white_note;
        if (i == 0) {
            pink_note = "level match off: " + std::to_string(integrated_lufs(run(s, off, pk)) - pk_in) + " LU";
            white_note = "level match off: " +
                         std::to_string(integrated_lufs(from(run(s, off, wh), half)) - integrated_lufs(from(wh, half))) + " LU";
        }
        const std::string name = tag + profile.choices[i];
        s.check_le(name + ", pink noise: |LUFS out - LUFS in|", std::fabs(d_pink), s.bar("level_match_lu"), "LU",
                   pink_note);
        s.check_le(name + ", white noise, second half: |LUFS out - LUFS in|", std::fabs(d_white), s.bar("level_match_lu"),
                   "LU", white_note);
    }
}

}  // namespace sonora::native::suites::finisher_checks
