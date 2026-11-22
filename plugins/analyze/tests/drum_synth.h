// SPDX-License-Identifier: GPL-3.0-or-later
//
// Synthetic drums for the tonematch-drum tests (plan ai.tone_match_drums §7,
// ai.tone_match_drums_neural §7): a seeded kick (a pitched body that sweeps
// down, a noise click, a sub) and snare (a body mode, ring partials, noise
// wires), each with per-hit velocity and timing. The truth of a test is the
// generator voice T plus a known native chain K; the owner's side is a voice
// O. Free, seeded, no recording and no sample.
#pragma once

#include <cmath>
#include <vector>

#include "tonematch_synth.h"

namespace sonora::analyze::test {

constexpr double kDrumPi = 3.14159265358979323846;

struct KickVoice {
    double body_hz = 60.0;
    double decay_s = 0.12;
    double click = 0.25;
    double sub = 0.3;
};

struct SnareVoice {
    double body_hz = 200.0;
    double body_decay_s = 0.05;
    double ring = 0.35;
    double ring_decay_s = 0.15;
    double wires = 0.5;
    double wires_decay_s = 0.1;
};

// High-passed noise: the difference of white noise is +6 dB/oct, enough
// click and wires above 2 kHz for the families to read.
inline double hp_noise(Rng& rng, double& prev) {
    const double n = rng.uniform();
    const double y = 0.5 * (n - prev);
    prev = n;
    return y;
}

// The last 100 ms of a hit fade out: a voice cut off while still sounding is a
// step, and a step is an onset to any detector (it fired at 0.6 s on the kick).
inline double hit_fade(std::size_t i, std::size_t n) {
    const std::size_t fade = static_cast<std::size_t>(0.1 * kSynthRate);
    return i + fade >= n ? double(n - i) / double(fade) : 1.0;
}

inline void add_kick(std::vector<float>& out, std::size_t at, double amp, const KickVoice& v, Rng& rng) {
    double phase = 0.0, prev = 0.0;
    const std::size_t n = static_cast<std::size_t>(0.6 * kSynthRate);
    for (std::size_t i = 0; i < n && at + i < out.size(); ++i) {
        const double t = double(i) / kSynthRate;
        phase += 2.0 * kDrumPi * v.body_hz * (1.0 + 0.5 * std::exp(-t / 0.02)) / kSynthRate;
        const double body = std::sin(phase) * std::exp(-t / v.decay_s);
        const double sub = v.sub * std::sin(2.0 * kDrumPi * 45.0 * t) * std::exp(-t / (1.2 * v.decay_s));
        const double click = v.click * hp_noise(rng, prev) * std::exp(-t / 0.003);
        out[at + i] += static_cast<float>(hit_fade(i, n) * amp * (0.8 * body + sub + click));
    }
}

inline void add_snare(std::vector<float>& out, std::size_t at, double amp, const SnareVoice& v, Rng& rng) {
    double prev = 0.0;
    const std::size_t n = static_cast<std::size_t>(0.5 * kSynthRate);
    for (std::size_t i = 0; i < n && at + i < out.size(); ++i) {
        const double t = double(i) / kSynthRate;
        const double body = std::sin(2.0 * kDrumPi * v.body_hz * t) * std::exp(-t / v.body_decay_s);
        const double ring = v.ring * (std::sin(2.0 * kDrumPi * 1.7 * v.body_hz * t) + 0.6 * std::sin(2.0 * kDrumPi * 2.6 * v.body_hz * t)) *
                            std::exp(-t / v.ring_decay_s);
        const double wires = v.wires * hp_noise(rng, prev) * std::exp(-t / v.wires_decay_s);
        out[at + i] += static_cast<float>(hit_fade(i, n) * amp * (0.7 * body + 0.3 * ring + wires));
    }
}

// Hits `spacing_s` apart from `first_s`, velocity 0.5..0.8 by a fixed cycle,
// timing jittered by up to +-10 ms from the seed.
template <class Voice, class AddFn>
inline MonoBuffer synth_hits(const Voice& voice, AddFn add, double seconds, std::uint64_t seed, double spacing_s,
                             double first_s = 0.5) {
    MonoBuffer b;
    b.sample_rate = kSynthRate;
    b.samples.assign(static_cast<std::size_t>(seconds * kSynthRate), 0.0f);
    Rng rng(seed), jitter(seed ^ 0xabcdef);
    const double vel[4] = {0.8, 0.6, 0.7, 0.5};
    int k = 0;
    for (double t = first_s; t + 0.45 < seconds; t += spacing_s, ++k) {
        const double at = t + 0.01 * jitter.uniform();
        add(b.samples, static_cast<std::size_t>(at * kSynthRate), vel[k % 4], voice, rng);
    }
    return b;
}

inline MonoBuffer synth_kicks(const KickVoice& v, double seconds, std::uint64_t seed, double spacing_s = 0.8) {
    return synth_hits(v, add_kick, seconds, seed, spacing_s);
}
inline MonoBuffer synth_snares(const SnareVoice& v, double seconds, std::uint64_t seed, double spacing_s = 0.8) {
    return synth_hits(v, add_snare, seconds, seed, spacing_s);
}

// A mix around `drums`: a sustained bass line, closed hats every 250 ms, one
// crash, and (when `other` is not empty) the other drum between the hits.
inline MonoBuffer synth_bed(double seconds, std::uint64_t seed, double crash_at_s = 3.1) {
    MonoBuffer b;
    b.sample_rate = kSynthRate;
    b.samples.assign(static_cast<std::size_t>(seconds * kSynthRate), 0.0f);
    Rng rng(seed);
    double prev = 0.0;
    for (std::size_t i = 0; i < b.samples.size(); ++i) {
        const double t = double(i) / kSynthRate;
        const double bass_f = std::fmod(std::floor(t / 2.0), 2.0) == 0.0 ? 55.0 : 73.4;
        double s = 0.15 * std::sin(2.0 * kDrumPi * bass_f * t) + 0.05 * std::sin(4.0 * kDrumPi * bass_f * t);
        const double hat_t = std::fmod(t, 0.25);
        s += 0.2 * hp_noise(rng, prev) * std::exp(-hat_t / 0.01);
        if (t >= crash_at_s) s += 0.15 * hp_noise(rng, prev) * std::exp(-(t - crash_at_s) / 0.8);
        b.samples[i] = static_cast<float>(s);
    }
    return b;
}

inline MonoBuffer add_buffers(const MonoBuffer& a, const MonoBuffer& b, double gain_b = 1.0) {
    MonoBuffer m = a;
    for (std::size_t i = 0; i < m.samples.size() && i < b.samples.size(); ++i)
        m.samples[i] += static_cast<float>(gain_b * double(b.samples[i]));
    return m;
}

// Reverb of a drum room, crudely: a decaying noise tail, 1 s, convolved by
// hand (offline, small) and mixed 1:1 with the dry hit. What "reverb-drenched"
// means to the honest-failure test.
inline MonoBuffer drench(const MonoBuffer& dry, double wet = 1.0) {
    const std::size_t len = static_cast<std::size_t>(1.0 * kSynthRate);
    Rng rng(99);
    std::vector<float> ir(len);
    for (std::size_t i = 0; i < len; ++i)
        ir[i] = static_cast<float>(rng.uniform() * std::exp(-double(i) / (0.3 * kSynthRate)) * 0.02);
    MonoBuffer out = dry;
    // Sparse: every 64th input sample only, which is plenty for a decay test.
    for (std::size_t i = 0; i < dry.samples.size(); i += 64) {
        const float x = dry.samples[i];
        if (std::fabs(x) < 1e-4f) continue;
        for (std::size_t k = 0; k < len && i + k < out.samples.size(); ++k) out.samples[i + k] += float(wet) * x * ir[k] * 3.0f;
    }
    return out;
}

}  // namespace sonora::analyze::test
