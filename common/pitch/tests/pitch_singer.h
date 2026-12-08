// SPDX-License-Identifier: GPL-3.0-or-later
//
// A synthetic singer with a known f0 at every frame, shared by the pYIN test
// here and the Vocal Glue tests of plugins/analyze. Nothing recorded, nothing
// third-party:
//
//   - a sung vowel: a harmonic series whose partial amplitudes follow a fixed
//     spectral envelope (formant resonances), so the formants are exactly the
//     same whatever the note's f0;
//   - sibilant bursts (6 kHz-centred noise) between the notes;
//   - additive noise at a stated SNR.
//
// The audio buffer is a template parameter (`samples`, `sample_rate`) so this
// header needs nothing from a module above common/pitch.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pitchsinger {

constexpr double kPi = 3.14159265358979323846;

// xorshift64*: the same bytes on every compiler (std::uniform_* does not).
class Rng {
public:
    explicit Rng(std::uint64_t seed) : s_(seed ? seed : 0x9e3779b97f4a7c15ull) {}
    double uniform() {  // [-1, 1)
        s_ ^= s_ >> 12, s_ ^= s_ << 25, s_ ^= s_ >> 27;
        const std::uint64_t r = s_ * 0x2545f4914f6cdd1dull;
        return double(r >> 11) / 4503599627370496.0 - 1.0;
    }

private:
    std::uint64_t s_;
};

struct Vowel {
    double f[5];
    double bw[5];
    // 3 resonances summed over a floor (the narrow test vowels), or, with
    // `cascade`, up to 5 resonators multiplied, after Klatt (JASA 67(3),
    // 1980), under a source tilt: a more realistic
    // vowel, with deeper valleys between narrower peaks.
    int n = 3;
    bool cascade = false;
};
inline Vowel vowel_a() { return {{700.0, 1200.0, 2600.0}, {110.0, 120.0, 160.0}}; }
inline Vowel vowel_i() { return {{300.0, 2300.0, 3000.0}, {70.0, 140.0, 180.0}}; }
// The same two vowels with resonances 3 times as wide: what a breathy or
// closed-mouth singer's envelope looks like, and a gentler test of the
// shifter's own envelope estimate.
inline Vowel vowel_a_wide() { return {{700.0, 1200.0, 2600.0}, {330.0, 360.0, 480.0}}; }
inline Vowel vowel_i_wide() { return {{300.0, 2300.0, 3000.0}, {210.0, 420.0, 540.0}}; }
// Klatt cascade, adult male /a/ and /i/ formants (Peterson and Barney 1952
// averages) with bandwidths of a sung vowel (60-130 Hz, Klatt 1980 table).
inline Vowel vowel_a_klatt() { return {{730.0, 1090.0, 2440.0, 3400.0, 4200.0}, {70.0, 90.0, 120.0, 250.0, 300.0}, 5, true}; }
inline Vowel vowel_i_klatt() { return {{270.0, 2290.0, 3010.0, 3400.0, 4200.0}, {60.0, 100.0, 140.0, 250.0, 300.0}, 5, true}; }

// The spectral envelope (linear) at `hz`.
inline double envelope(const Vowel& v, double hz) {
    if (v.cascade) {
        // Each resonance is a peak of height F/B on a flat shelf (unity gain
        // above it, as the higher poles of a real tract make up for the
        // cascade's own roll-off), under a -4.5 dB/octave source tilt.
        double g = std::pow(150.0 / std::max(hz, 150.0), 0.75);
        for (int i = 0; i < v.n; ++i) {
            const double r = hz / v.f[i];
            const double re = 1.0 - r * r, im = r * v.bw[i] / v.f[i];
            g /= std::sqrt(re * re + im * im);
            if (r > 1.0) g *= r * r;
        }
        return g;
    }
    double g = 0.004;
    const double amp[3] = {1.0, 0.7, 0.35};
    for (int i = 0; i < 3; ++i) {
        const double d = (hz - v.f[i]) / v.bw[i];
        g += amp[i] / (1.0 + d * d);
    }
    return g;
}

struct SungNote {
    double midi = 60.0;
    double seconds = 0.7;
    Vowel vowel = vowel_a();
    double vibrato_cents = 0.0;
    bool sibilant_after = true;
};

inline double midi_hz(double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }

template <class Audio>
struct SungLineOf {
    Audio audio;
    std::vector<std::size_t> starts, ends;  // frames of each sung note
};

// Notes of constant RMS 0.1 (before envelope). The oscillator is a wavetable
// of one period, rebuilt per note from the envelope; a 16384-point table with
// linear interpolation keeps its image error under -80 dB.
template <class Audio>
SungLineOf<Audio> sing_into(const std::vector<SungNote>& notes, double rate, std::uint64_t seed, double gap_s) {
    SungLineOf<Audio> out;
    out.audio.sample_rate = rate;
    Rng rng(seed);
    constexpr std::size_t kTable = 16384;
    std::vector<double> table(kTable);
    std::vector<float>& x = out.audio.samples;
    x.assign(static_cast<std::size_t>(0.1 * rate), 0.0f);
    double hp_prev_in = 0.0, hp_prev_out = 0.0;
    for (const SungNote& n : notes) {
        const double f0 = midi_hz(n.midi);
        std::fill(table.begin(), table.end(), 0.0);
        const int top = std::max(1, static_cast<int>(std::min(80.0, 0.45 * rate / f0)));
        for (int k = 1; k <= top; ++k) {
            const double a = envelope(n.vowel, k * f0);
            const double phase = 2.0 * kPi * 0.37 * std::fmod(double(k) * double(k) * 0.618, 1.0);
            std::complex<double> z = std::polar(1.0, phase), step = std::polar(1.0, 2.0 * kPi * k / double(kTable));
            for (std::size_t i = 0; i < kTable; ++i) {
                table[i] += a * z.real();
                z *= step;
            }
        }
        double ms = 0.0;
        for (double v : table) ms += v * v;
        const double norm = 0.1 / std::sqrt(ms / double(kTable));
        const auto len = static_cast<std::size_t>(n.seconds * rate);
        const std::size_t first = x.size();
        out.starts.push_back(first);
        x.resize(first + len);
        double phase = 0.0;
        const double fade = 0.015 * rate;
        for (std::size_t i = 0; i < len; ++i) {
            const double t = double(i) / rate;
            const double vib = n.vibrato_cents * std::sin(2.0 * kPi * 5.5 * t);
            const double hz = f0 * std::exp2(vib / 1200.0);
            phase += hz / rate;
            phase -= std::floor(phase);
            const double pos = phase * double(kTable);
            const std::size_t i0 = static_cast<std::size_t>(pos) % kTable, i1 = (i0 + 1) % kTable;
            const double fr = pos - std::floor(pos);
            const double env = std::min({1.0, double(i) / fade, double(len - i) / fade});
            x[first + i] = static_cast<float>(norm * env * (table[i0] * (1.0 - fr) + table[i1] * fr));
        }
        out.ends.push_back(x.size());
        const auto gap = static_cast<std::size_t>(gap_s * rate);
        const std::size_t g0 = x.size();
        x.resize(g0 + gap, 0.0f);
        if (n.sibilant_after) {
            // 6 kHz-centred hiss: white noise through a first-order high-pass
            // (5 kHz corner) with a raised-cosine envelope over 80 % of the gap.
            const double c = std::exp(-2.0 * kPi * 5000.0 / rate);
            const auto burst = static_cast<std::size_t>(0.8 * double(gap));
            for (std::size_t i = 0; i < burst; ++i) {
                const double w = rng.uniform() * 0.08;
                const double y = c * (hp_prev_out + w - hp_prev_in);
                hp_prev_in = w, hp_prev_out = y;
                x[g0 + gap / 10 + i] += static_cast<float>(y * (0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(burst))));
            }
        }
    }
    x.resize(x.size() + static_cast<std::size_t>(0.1 * rate), 0.0f);
    return out;
}

// The 28 notes the tracker and segmenter bars are measured on.
inline std::vector<SungNote> melody() {
    const double m[] = {55, 57, 59, 60, 62, 64, 65, 67, 69, 71, 72, 74, 76, 72, 67, 64, 60, 55, 79, 81, 81, 62, 48, 52, 50, 67, 71, 74};
    std::vector<SungNote> v;
    for (std::size_t i = 0; i < sizeof(m) / sizeof(m[0]); ++i) {
        SungNote n;
        n.midi = m[i];
        n.seconds = 0.45;
        n.vibrato_cents = (i % 3 == 0) ? 0.0 : 35.0;
        n.vowel = (i % 2) ? vowel_i() : vowel_a_wide();
        n.sibilant_after = (i % 2) != 0;
        v.push_back(n);
    }
    return v;
}

// White noise, or a low-pass-heavy mixture (about -6 dB/octave below 1 kHz,
// the worst case for a period detector: low lags correlate), at `snr_db`
// against the sung part's RMS.
template <class Audio>
void add_noise(std::vector<float>& x, const SungLineOf<Audio>& line, std::size_t notes, double snr_db, bool pink,
               std::uint64_t seed) {
    double e = 0.0;
    std::size_t n = 0;
    for (std::size_t k = 0; k < notes; ++k)
        for (std::size_t i = line.starts[k]; i < line.ends[k]; ++i) e += double(x[i]) * double(x[i]), ++n;
    const double amp = std::sqrt(e / double(n)) * std::pow(10.0, -snr_db / 20.0) * std::sqrt(3.0);
    Rng rng(seed);
    double lp = 0.0, lp2 = 0.0;
    for (float& v : x) {
        const double w = rng.uniform() * amp;
        if (!pink) {
            v += float(w);
        } else {
            lp = 0.95 * lp + 0.05 * w;
            lp2 = 0.8 * lp2 + 0.2 * w;
            v += float(0.5 * w + 1.5 * lp2 + 3.0 * lp);
        }
    }
}

}  // namespace pitchsinger
