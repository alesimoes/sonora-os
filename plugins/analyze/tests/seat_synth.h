// SPDX-License-Identifier: GPL-3.0-or-later
//
// Synthetic material for the Seat tests (ADR-0312, plan §7). Nothing recorded,
// nothing third-party. A "voice" here is syllables of noise whose long-term
// spectrum is a curve we choose (frequency-domain synthesis, random phase):
// its tone is known exactly, its crest is the Gaussian's (about 12-13 dB, in
// the plan's 8-14 dB band), and a planted fault (a dip, a bump) is a number the
// search must find. The bed is pink noise. Sibilants are 6 kHz-centred bursts.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

#include "chain_renderer.h"
#include "harmony_dsp.h"
#include "seat_measure.h"
#include "sonora/analyze/tone_search.h"
#include "sonora/dsp/loudness.h"
#include "vocalglue_synth.h"

namespace sonora::analyze::seattest {

constexpr double kRate = 48000.0;
using Buf = std::vector<float>;
using vgtest::check;
using vgtest::failures;
using vgtest::quick;
using vocalglue::Rng;

inline double gauss(Rng& r) {
    const double u1 = 0.5 * (r.uniform() + 1.0) + 1e-12, u2 = 0.5 * (r.uniform() + 1.0);
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * vgtest::kPi * u2);
}

// Noise of `n` samples at RMS 1 whose third-octave band level (dB) follows
// `level_db(hz)`: |X(f)|^2 = 10^(level/10) / f (a band of constant relative
// width holds power in proportion to f), random phase, zero below 60 Hz and
// above 14 kHz.
inline Buf shaped_noise(std::size_t n, std::uint64_t seed, const std::function<double(double)>& level_db) {
    std::size_t big = 1;
    while (big < n) big <<= 1;
    std::vector<std::complex<double>> x(big);
    Rng rng(seed);
    for (std::size_t k = 1; k < big / 2; ++k) {
        const double hz = double(k) * kRate / double(big);
        if (hz < 60.0 || hz > 14000.0) continue;
        const double mag = std::sqrt(std::pow(10.0, level_db(hz) / 10.0) / hz);
        const double ph = vgtest::kPi * (rng.uniform() + 1.0);
        x[k] = std::polar(mag, ph);
        x[big - k] = std::conj(x[k]);
    }
    vgtest::fft(x, true);
    Buf out(n);
    double ms = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = static_cast<float>(x[i].real());
        ms += double(out[i]) * double(out[i]);
    }
    const float g = static_cast<float>(1.0 / std::sqrt(ms / double(n) + 1e-30));
    for (float& v : out) v *= g;
    return out;
}

inline double target_db(double hz) { return vocalglue::builtin_seat_curve_db(hz); }

// Voice-like: syllables of `on_s` with a rest of `gap_s`, RMS `rms` inside a
// syllable, 15 ms fades. `shape` is the spectrum (default: the built-in
// target curve). `bursts` puts a sibilant burst in every rest; burst k is
// scaled by `burst_gain[k % size]`.
struct VoiceSpec {
    double seconds = 20.0;
    double on_s = 0.7, gap_s = 0.14;
    double rms = 0.1;
    std::uint64_t seed = 1;
    std::function<double(double)> shape = target_db;
    bool bursts = false;
    std::vector<double> burst_gain = {1.0};
    std::vector<double> syllable_db = {0.0};  // level offset per syllable, cycled
};

inline Buf voice(const VoiceSpec& s) {
    const std::size_t n = static_cast<std::size_t>(s.seconds * kRate);
    Buf body = shaped_noise(n, s.seed, s.shape);
    Buf out(n, 0.0f);
    Rng rng(s.seed * 77 + 5);
    const std::size_t on = static_cast<std::size_t>(s.on_s * kRate), gap = static_cast<std::size_t>(s.gap_s * kRate);
    const std::size_t fade = static_cast<std::size_t>(0.015 * kRate);
    double hp_in = 0.0, hp_out = 0.0;
    const double c = std::exp(-2.0 * vgtest::kPi * 5000.0 / kRate);
    std::size_t k = 0;
    for (std::size_t at = static_cast<std::size_t>(0.05 * kRate); at + on + gap <= n; at += on + gap, ++k) {
        const double g = s.rms * std::pow(10.0, s.syllable_db[k % s.syllable_db.size()] / 20.0);
        for (std::size_t i = 0; i < on; ++i) {
            const double e = std::min({1.0, double(i) / double(fade), double(on - i) / double(fade)});
            out[at + i] = static_cast<float>(g * e * body[at + i]);
        }
        if (!s.bursts) continue;
        // First-order high-pass (5 kHz) noise under a raised cosine: a fricative.
        const std::size_t burst = static_cast<std::size_t>(0.8 * double(gap));
        const double bg = s.burst_gain[k % s.burst_gain.size()];
        for (std::size_t i = 0; i < burst; ++i) {
            const double w = rng.uniform() * 0.12;
            const double y = c * (hp_out + w - hp_in);
            hp_in = w;
            hp_out = y;
            out[at + on + gap / 10 + i] += static_cast<float>(bg * y * (0.5 - 0.5 * std::cos(2.0 * vgtest::kPi * double(i) / double(burst))));
        }
    }
    return out;
}

// Pink noise at RMS 1 (P. Kellet's economy filter of white noise).
inline Buf pink(std::size_t n, std::uint64_t seed) {
    Rng rng(seed);
    Buf out(n);
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, ms = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = rng.uniform();
        b0 = 0.99886 * b0 + w * 0.0555179;
        b1 = 0.99332 * b1 + w * 0.0750759;
        b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856;
        b4 = 0.55000 * b4 + w * 0.5329522;
        b5 = -0.7616 * b5 - w * 0.0168980;
        const double y = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362;
        b6 = w * 0.115926;
        out[i] = static_cast<float>(y);
        ms += y * y;
    }
    const float g = static_cast<float>(1.0 / std::sqrt(ms / double(n)));
    for (float& v : out) v *= g;
    return out;
}

inline Buf scaled(const Buf& x, double db) {
    Buf y = x;
    const float g = static_cast<float>(std::pow(10.0, db / 20.0));
    for (float& v : y) v *= g;
    return y;
}

inline Buf plus(const Buf& a, const Buf& b) {
    Buf y = a;
    for (std::size_t i = 0; i < y.size() && i < b.size(); ++i) y[i] += b[i];
    return y;
}

inline ProposalStep step(const char* plugin, std::vector<ProposalParam> params) {
    ProposalStep s;
    s.plugin_id = plugin;
    s.params = std::move(params);
    return s;
}

// A signal through native steps, as the host would run them.
inline Buf through(const std::vector<ProposalStep>& steps, const Buf& x) {
    tonematch::NativeChainRenderer r;
    ChainProposal c;
    c.steps = steps;
    std::vector<std::vector<float>> ch(1, x);
    std::string err;
    if (!r.render_planar(c, ch, kRate, err)) {
        std::fprintf(stderr, "FAIL: render: %s\n", err.c_str());
        ++failures();
        return x;
    }
    return ch[0];
}

inline Buf bell(const Buf& x, double hz, double gain_db, double q = 1.0) {
    return through({step("eq", {{"bell1_on", 1.0}, {"bell1_freq", hz}, {"bell1_gain", gain_db}, {"bell1_q", q}})}, x);
}

inline double lufs(const Buf& x) {
    dsp::LoudnessMeter m;
    m.prepare(kRate, 1, nullptr, false);
    for (std::size_t i = 0; i < x.size(); i += 4096) {
        const float* ch[1] = {x.data() + i};
        m.process(ch, static_cast<std::uint32_t>(std::min<std::size_t>(4096, x.size() - i)));
    }
    return m.integrated_lufs();
}

inline MonoBuffer mono(const Buf& x) {
    MonoBuffer m;
    m.sample_rate = kRate;
    m.samples = x;
    return m;
}

inline double db10(double p) { return 10.0 * std::log10(std::max(p, 1e-30)); }

}  // namespace sonora::analyze::seattest
