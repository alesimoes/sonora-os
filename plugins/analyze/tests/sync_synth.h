// SPDX-License-Identifier: GPL-3.0-or-later
//
// Generators with known truth for the Sync Tracks tests (brain/research/
// sync-tracks-validation.md section 2). One integer generator, SplitMix64,
// with uniform and normal values derived by hand (Box-Muller): the
// standard library's distributions differ between implementations, and
// the nightly's MSVC job must see the same signals. Every note's nominal
// time and deviation are whole frames, so no generator interpolates.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <vector>

namespace sync_synth {

constexpr double kRate = 48000.0;
constexpr double kPi = 3.14159265358979323846;

inline bool quick() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q && *q && *q != '0';
}

struct Rng {
    std::uint64_t s;
    explicit Rng(std::uint64_t seed) : s(seed) {}
    std::uint64_t next() {
        std::uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    double uniform() { return double(next() >> 11) * (1.0 / 9007199254740992.0); }  // [0, 1)
    double symmetric() { return 2.0 * uniform() - 1.0; }
    double normal() {
        const double u1 = std::max(uniform(), 1e-300), u2 = uniform();
        return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * kPi * u2);
    }
};

struct Note {
    double time = 0.0;  // nominal, frames (whole)
    double dev = 0.0;   // the deviation the test put there, frames (whole)
    double level = 1.0;
    int pitch = 0;      // index into the generator's scale
    double tau = 0.06;  // burst decay, seconds
    double at() const { return time + dev; }
};

using Notes = std::vector<Note>;

inline double frames(double ms) { return std::round(ms * kRate / 1000.0); }
inline std::vector<float> silence(double seconds) { return std::vector<float>(std::size_t(seconds * kRate), 0.0f); }

// ---- timelines and patterns ----

// Beat times (frames) for `n` beats from `first_s`, beat k lasting
// 60 / bpm(k) seconds: constant, drift, walk and step are bpm functions.
inline std::vector<double> beat_times(int n, double first_s, const std::function<double(int)>& bpm) {
    std::vector<double> b;
    double t = first_s;
    for (int k = 0; k < n; ++k) {
        b.push_back(std::round(t * kRate));
        t += 60.0 / bpm(k);
    }
    return b;
}

inline std::vector<double> constant_beats(double bpm, double seconds, double first_s = 0.5) {
    return beat_times(int((seconds - first_s - 0.4) * bpm / 60.0), first_s, [bpm](int) { return bpm; });
}

// Positions at fraction `f` of each beat (the last beat has no successor).
inline Notes at_fractions(const std::vector<double>& beats, const std::vector<double>& f, int pitch_step = 0) {
    Notes v;
    for (std::size_t k = 0; k + 1 < beats.size(); ++k)
        for (double x : f) {
            Note n;
            n.time = std::round(beats[k] + x * (beats[k + 1] - beats[k]));
            n.pitch = int(v.size()) * pitch_step;
            v.push_back(n);
        }
    return v;
}

inline Notes eighths(const std::vector<double>& b) { return at_fractions(b, {0.0, 0.5}, 1); }
inline Notes sixteenths(const std::vector<double>& b) { return at_fractions(b, {0.0, 0.25, 0.5, 0.75}, 1); }
inline Notes quarters(const std::vector<double>& b) { return at_fractions(b, {0.0}, 1); }

// Validation S6 (54fa0e7e2): quarter notes with a syncopated sixteenth on
// beat 3's last quarter every second bar, so over 80 % of notes are free.
inline Notes quarters_syncopated(const std::vector<double>& b) {
    Notes v;
    for (std::size_t k = 0; k + 1 < b.size(); ++k) {
        Note n;
        n.time = b[k];
        n.pitch = int(k);
        v.push_back(n);
        if (k % 8 == 6) {
            n.time = std::round(b[k] + 0.75 * (b[k + 1] - b[k]));
            n.pitch = int(k) + 3;
            v.push_back(n);
        }
    }
    return v;
}

// Validation S6b: two to four notes a beat on the sixteenth grid.
inline Notes dense_bassline(const std::vector<double>& b, std::uint64_t seed) {
    Rng g(seed);
    Notes v;
    for (std::size_t k = 0; k + 1 < b.size(); ++k) {
        const double u = g.uniform();
        const std::vector<double> f = u < 0.34 ? std::vector<double>{0.0, 0.5}
                                    : u < 0.67 ? std::vector<double>{0.0, 0.5, 0.75}
                                               : std::vector<double>{0.0, 0.25, 0.5, 0.75};
        for (double x : f) {
            Note n;
            n.time = std::round(b[k] + x * (b[k + 1] - b[k]));
            n.pitch = int(v.size());
            v.push_back(n);
        }
    }
    return v;
}

// One note a beat, and in about one beat in ten a syncopated sixteenth on
// the beat's last quarter ("bassline", validation 2).
inline Notes bassline(const std::vector<double>& b, std::uint64_t seed) {
    Rng g(seed);
    Notes v;
    for (std::size_t k = 0; k + 1 < b.size(); ++k) {
        Note n;
        n.time = b[k];
        n.pitch = int(k);
        v.push_back(n);
        if (g.uniform() < 0.1) {
            n.time = std::round(b[k] + 0.75 * (b[k + 1] - b[k]));
            n.pitch = int(k) + 3;
            v.push_back(n);
        }
    }
    return v;
}

// Kick on 1 and 3, snare on 2 and 4, hat on eighths: three note lists.
struct Kit {
    Notes kick, snare, hat;
};
inline Kit kit(const std::vector<double>& b, bool sixteenth_hats = false) {
    Kit k;
    for (std::size_t i = 0; i + 1 < b.size(); ++i) {
        Note n;
        n.time = b[i];
        (i % 2 == 0 ? k.kick : k.snare).push_back(n);
        const int sub = sixteenth_hats ? 4 : 2;
        for (int s = 0; s < sub; ++s) {
            n.time = std::round(b[i] + s * (b[i + 1] - b[i]) / sub);
            n.level = s == 0 ? 1.0 : 0.7;
            k.hat.push_back(n);
        }
    }
    return k;
}

// ---- modifiers on note lists ----

inline void offset(Notes& v, double ms) {
    for (Note& n : v) n.dev += frames(ms);
}
inline void piecewise(Notes& v, const std::function<double(std::size_t, const Note&)>& ms) {
    for (std::size_t i = 0; i < v.size(); ++i) v[i].dev += frames(ms(i, v[i]));
}
inline void jitter(Notes& v, double sd_ms, double max_ms, std::uint64_t seed) {
    Rng g(seed);
    for (Note& n : v) n.dev += frames(std::clamp(sd_ms * g.normal(), -max_ms, max_ms));
}
// Validation 2, `human(sd_beat, sd_note)` (822db682f): how a part is
// really late or early. Every note inside one beat (the on-beat note and all
// that follow it before the next beat, on every part given) shares one
// N(0, sd_beat) deviation, independent from beat to beat (no accumulation),
// and each note adds its own N(0, sd_note).
inline void human(std::vector<Notes*> parts, const std::vector<double>& beats, double sd_beat, double sd_note,
                  std::uint64_t seed, std::vector<double>* shared_out = nullptr) {
    Rng g(seed);
    std::vector<double> shared;
    for (std::size_t i = 0; i <= beats.size(); ++i) shared.push_back(sd_beat * g.normal());
    if (shared_out) *shared_out = shared;  // ms, one per beat
    for (Notes* v : parts)
        for (Note& n : *v) {
            const auto it = std::upper_bound(beats.begin(), beats.end(), n.time);
            const std::size_t b = it == beats.begin() ? 0 : std::size_t(it - beats.begin()) - 1;
            n.dev += frames(shared[b] + sd_note * g.normal());
        }
}

inline void levels(Notes& v, double db, std::uint64_t seed) {
    Rng g(seed);
    for (Note& n : v) n.level *= std::pow(10.0, db * g.symmetric() / 20.0);
}
// Off-beat eighths at fraction r of the beat (validation `swing`).
inline void swing(Notes& v, const std::vector<double>& beats, double r) {
    for (Note& n : v)
        for (std::size_t k = 0; k + 1 < beats.size(); ++k) {
            const double mid = std::round(beats[k] + 0.5 * (beats[k + 1] - beats[k]));
            if (n.time == mid) n.time = std::round(beats[k] + r * (beats[k + 1] - beats[k]));
        }
}

// ---- signals ----

inline void put(std::vector<float>& x, std::int64_t i, double v) {
    if (i >= 0 && i < std::int64_t(x.size())) x[std::size_t(i)] += float(v);
}

inline double raised_cosine(double t, double rise) { return t >= rise ? 1.0 : 0.5 - 0.5 * std::cos(kPi * t / rise); }

// A 2 kHz tone under a 0.5 ms rise and a 5 ms decay: the sharpest attack.
inline void click(std::vector<float>& x, const Notes& v) {
    for (const Note& n : v) {
        const std::int64_t a = std::int64_t(n.at());
        for (std::int64_t i = 0; i < std::int64_t(0.03 * kRate); ++i) {
            const double t = double(i) / kRate;
            put(x, a + i, 0.5 * n.level * raised_cosine(t, 0.0005) * std::exp(-t / 0.005) * std::sin(2.0 * kPi * 2000.0 * t));
        }
    }
}

// Drum-like: white noise, 1 ms rise, decay `tau`; `kick` adds a 60 Hz
// thump with a pitch drop.
inline void burst(std::vector<float>& x, const Notes& v, std::uint64_t seed, bool kick = false, double amp = 0.5) {
    Rng g(seed);
    for (const Note& n : v) {
        const std::int64_t a = std::int64_t(n.at());
        const std::int64_t len = std::int64_t(6.0 * n.tau * kRate);
        double ph = 0.0;
        for (std::int64_t i = 0; i < len; ++i) {
            const double t = double(i) / kRate;
            const double e = raised_cosine(t, 0.001) * std::exp(-t / n.tau);
            double s = 0.7 * g.symmetric();
            if (kick) {
                ph += 2.0 * kPi * (60.0 + 60.0 * std::exp(-t / 0.02)) / kRate;
                s = 0.5 * s + 0.9 * std::sin(ph);
            }
            put(x, a + i, amp * n.level * e * s);
        }
    }
}

inline void kit_signal(std::vector<float>& x, const Kit& k, std::uint64_t seed) {
    Notes kick = k.kick, snare = k.snare, hat = k.hat;
    for (Note& n : kick) n.tau = 0.12;
    for (Note& n : snare) n.tau = 0.07;
    for (Note& n : hat) n.tau = 0.03, n.level *= 0.5;
    burst(x, kick, seed, true);
    burst(x, snare, seed + 1);
    burst(x, hat, seed + 2);
}

// Harmonic bass: no quiet frame; each note rings until 30 ms after the
// next starts; an optional 4 ms pluck at -20 dB.
inline void bass(std::vector<float>& x, const Notes& v, bool pluck, std::uint64_t seed) {
    static const double kScale[] = {41.2, 49.0, 55.0, 61.7, 73.4, 82.4, 98.0, 110.0};
    Rng g(seed);
    for (std::size_t k = 0; k < v.size(); ++k) {
        const std::int64_t a = std::int64_t(v[k].at());
        const std::int64_t stop = k + 1 < v.size() ? std::int64_t(v[k + 1].at()) + std::int64_t(0.03 * kRate)
                                                   : a + std::int64_t(1.0 * kRate);
        const double f0 = kScale[std::size_t(std::abs(v[k].pitch)) % 8];
        for (std::int64_t i = 0; a + i < stop; ++i) {
            const double t = double(i) / kRate;
            const double rel = std::min(1.0, double(stop - a - i) / (0.005 * kRate));
            double s = 0.0;
            for (int h = 1; h <= 8; ++h) s += std::sin(2.0 * kPi * f0 * h * (1.0 + 0.0003 * h * h) * t) / h;
            put(x, a + i, 0.22 * v[k].level * raised_cosine(t, 0.008) * std::exp(-t / 1.2) * rel * s);
        }
        if (pluck) {
            double prev = 0.0;
            for (std::int64_t i = 0; i < std::int64_t(0.004 * kRate); ++i) {
                const double w = g.symmetric();
                put(x, a + i, 0.05 * (w - prev));
                prev = w;
            }
        }
    }
}

// Guitar: chords through tanh(8x) at constant level, crossfading into each
// other over 3 ms, pink-ish noise at -40 dB, an optional 2 ms pick. `minor`
// and `major` give triads instead of the power chord (S28).
enum class Chord { power, minor, major };
inline void guitar(std::vector<float>& x, const Notes& v, bool pick, std::uint64_t seed, Chord chord = Chord::power) {
    static const double kRoots[] = {82.4, 110.0, 98.0, 146.8, 130.8, 196.0, 164.8, 123.5};
    Rng g(seed);
    const std::int64_t xf = std::int64_t(0.003 * kRate);
    double pink = 0.0;
    for (std::size_t k = 0; k < v.size(); ++k) {
        const std::int64_t a = std::int64_t(v[k].at());
        const std::int64_t stop = k + 1 < v.size() ? std::int64_t(v[k + 1].at()) + xf : std::int64_t(x.size());
        const double r = kRoots[std::size_t(std::abs(v[k].pitch)) % 8];
        const double third = chord == Chord::minor ? std::pow(2.0, 3.0 / 12.0) : std::pow(2.0, 4.0 / 12.0);
        const double f[3] = {r, chord == Chord::power ? r * 1.5 : r * third, chord == Chord::power ? r * 2.0 : r * 1.5};
        for (std::int64_t i = 0; a + i < stop; ++i) {
            const double t = double(i) / kRate;
            const double in = std::min(1.0, double(i) / double(xf));
            const double out = std::min(1.0, double(stop - a - i) / double(xf));
            double s = 0.0;
            for (double fk : f)
                for (int h = 1; h <= 4; ++h) s += std::sin(2.0 * kPi * fk * h * t) / (h * 3.0);
            put(x, a + i, 0.3 * v[k].level * std::tanh(8.0 * 0.3 * s) * std::min(in, out));
        }
        if (pick)
            for (std::int64_t i = 0; i < std::int64_t(0.002 * kRate); ++i) put(x, a + i, 0.08 * g.symmetric());
    }
    for (float& s : x) {
        pink = 0.95 * pink + 0.05 * g.symmetric();
        s += float(0.003 * pink);
    }
}

// Six slowly detuning sines with a 2 s swell: must be left alone.
inline void pad(std::vector<float>& x) {
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = double(i) / kRate;
        double s = 0.0;
        for (int k = 0; k < 6; ++k) s += std::sin(2.0 * kPi * (220.0 * (1.0 + 0.25 * k) + 0.3 * k * t) * t);
        x[i] += float(0.06 * std::min(1.0, t / 2.0) * s);
    }
}

// Bursts at random times, `per_s` a second on average.
inline Notes poisson(double seconds, double per_s, std::uint64_t seed) {
    Rng g(seed);
    Notes v;
    for (double t = 0.3;;) {
        t += -std::log(std::max(1e-12, 1.0 - g.uniform())) / per_s;
        if (t > seconds - 0.5) break;
        Note n;
        n.time = std::round(t * kRate);
        n.tau = 0.03;
        v.push_back(n);
    }
    return v;
}

inline void noise(std::vector<float>& x, double snr_db, std::uint64_t seed) {
    double e = 0.0;
    for (float s : x) e += double(s) * s;
    const double rms = std::sqrt(e / double(std::max<std::size_t>(1, x.size()))) * std::pow(10.0, -snr_db / 20.0);
    Rng g(seed);
    for (float& s : x) s += float(rms * std::sqrt(3.0) * g.symmetric());
}

inline void bleed(std::vector<float>& x, const std::vector<float>& other, double db, double delay_ms) {
    const std::int64_t d = std::int64_t(frames(delay_ms));
    const double gain = std::pow(10.0, db / 20.0);
    for (std::int64_t i = 0; i < std::int64_t(x.size()); ++i)
        if (i - d >= 0 && i - d < std::int64_t(other.size())) x[std::size_t(i)] += float(gain * other[std::size_t(i - d)]);
}

// A group member: the same source delayed by whole frames, scaled, maybe inverted.
inline std::vector<float> mic(const std::vector<float>& src, double delay_ms, double gain_db, bool invert) {
    std::vector<float> y(src.size(), 0.0f);
    const std::int64_t d = std::int64_t(frames(delay_ms));
    const double g = std::pow(10.0, gain_db / 20.0) * (invert ? -1.0 : 1.0);
    for (std::int64_t i = d; i < std::int64_t(y.size()); ++i) y[std::size_t(i)] = float(g * src[std::size_t(i - d)]);
    return y;
}

}  // namespace sync_synth
