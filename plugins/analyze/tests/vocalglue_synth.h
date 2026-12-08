// SPDX-License-Identifier: GPL-3.0-or-later
//
// Synthetic material and measures for the Vocal Glue tests (ADR-0312/0313,
// plan §7). Nothing recorded, nothing third-party:
//
//   - a sung vowel: a harmonic series whose partial amplitudes follow a fixed
//     spectral envelope (three formant resonances), so the formants are
//     exactly the same whatever the note's f0. That is the definition of a
//     formant-preserved shift, and it gives the tests a ground truth;
//   - sibilant bursts (6 kHz-centred noise) between the notes;
//   - triad progressions in a known key for the key pass;
//   - measures: f0 of a note, onset time, 5-10 kHz energy, cepstral
//     envelope (the log spectrum, liftered under one pitch period).
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "harmony_dsp.h"
#include "sonora/analyze/tone_search.h"
#include "sonora/pitch/pyin_tracker.h"
#include "sonora/pitch/tracker.h"
#include "sonora/wav_writer.h"

namespace sonora::analyze::vgtest {

constexpr double kPi = 3.14159265358979323846;

inline int& failures() {
    static int n = 0;
    return n;
}

inline void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
        ++failures();
    }
}

inline bool quick() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q && *q && std::string(q) != "0";
}

using vocalglue::Rng;

// ---- the voice -----------------------------------------------------------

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

struct SungLine {
    MonoBuffer audio;
    std::vector<std::size_t> starts, ends;  // frames of each sung note
};

// Notes of constant RMS 0.1 (before envelope). The oscillator is a wavetable
// of one period, rebuilt per note from the envelope; a 16384-point table with
// linear interpolation keeps its image error under -80 dB.
inline SungLine sing(const std::vector<SungNote>& notes, double rate, std::uint64_t seed, double gap_s = 0.14) {
    SungLine out;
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

// C major, one octave up and down: the lead the harmony tests sing.
inline std::vector<SungNote> c_major_melody(const Vowel& even = vowel_a(), const Vowel& odd = vowel_i()) {
    const double m[] = {60, 62, 64, 65, 67, 69, 71, 72, 71, 67, 64, 60};
    std::vector<SungNote> v;
    for (std::size_t i = 0; i < sizeof(m) / sizeof(m[0]); ++i) {
        SungNote n;
        n.midi = m[i];
        n.vowel = (i % 2 == 0) ? even : odd;
        v.push_back(n);
    }
    return v;
}

// ---- the mix for the key pass --------------------------------------------

inline void add_partials(std::vector<float>& x, double rate, double hz, double amp, std::size_t from, std::size_t n) {
    const double fade = 0.02 * rate;
    for (int h = 1; h <= 4; ++h) {
        const double w = 2.0 * kPi * hz * h / rate;
        for (std::size_t i = 0; i < n; ++i) {
            const double env = std::min({1.0, double(i) / fade, double(n - i) / fade});
            x[from + i] += static_cast<float>(amp / h * env * std::sin(w * double(i)));
        }
    }
}

// I-IV-I-V-I (i-iv-i-V-i in minor), 2 s a chord.
inline std::vector<float> progression(int tonic, bool minor, double rate) {
    struct Chord {
        int degree;
        bool minor;
    };
    const std::vector<Chord> chords = {{0, minor}, {5, minor}, {0, minor}, {7, false}, {0, minor}};
    const std::size_t per = static_cast<std::size_t>(2.0 * rate);
    std::vector<float> x(per * chords.size(), 0.0f);
    for (std::size_t c = 0; c < chords.size(); ++c) {
        const int root = 60 + tonic + chords[c].degree;
        add_partials(x, rate, midi_hz(root - 12), 0.1, c * per, per);
        add_partials(x, rate, midi_hz(root), 0.08, c * per, per);
        add_partials(x, rate, midi_hz(root + (chords[c].minor ? 3 : 4)), 0.08, c * per, per);
        add_partials(x, rate, midi_hz(root + 7), 0.08, c * per, per);
    }
    return x;
}

// ---- measures ------------------------------------------------------------

// Median f0 of x[from, to) as fractional MIDI, from the module's pYIN: plain
// YIN falls an octave on the five-resonance Klatt vowel, which would be the
// measure's fault, not the voice's.
inline double median_midi(const std::vector<float>& x, double rate, std::size_t from, std::size_t to) {
    pitch::PyinTracker tr;
    pitch::Contour c;
    std::string why;
    const std::vector<float> seg(x.begin() + static_cast<std::ptrdiff_t>(from), x.begin() + static_cast<std::ptrdiff_t>(to));
    if (!tr.track(seg, static_cast<std::uint32_t>(rate), c, why)) return -1.0;
    std::vector<double> v;
    for (const auto& f : c.frames)
        if (f.voiced) v.push_back(69.0 + double(f.cents) / 100.0);
    if (v.size() < 8) return -1.0;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

// First frame at or after `from` whose 2 ms RMS passes `level`.
inline std::size_t onset(const std::vector<float>& x, double rate, std::size_t from, std::size_t to, double level) {
    const auto b = static_cast<std::size_t>(0.002 * rate);
    for (std::size_t i = from; i + b < std::min(to, x.size()); i += b / 2) {
        double ms = 0.0;
        for (std::size_t k = 0; k < b; ++k) ms += double(x[i + k]) * double(x[i + k]);
        if (std::sqrt(ms / double(b)) > level) return i;
    }
    return to;
}

// Amplitude, in cents, of the 5.5 Hz vibrato of x[from, to) (the synthetic
// singer's rate): the YIN track fitted by least squares with
// a sin + b cos + c + d t, so a slow drift or a note's own pitch is not
// vibrato and the phase is free. Negative when the note is not tracked.
inline double vibrato_amplitude_cents(const std::vector<float>& x, double rate, std::size_t from, std::size_t to,
                                      double hz = 5.5) {
    pitch::YinTracker tr;
    pitch::Contour c;
    std::string why;
    const std::vector<float> seg(x.begin() + static_cast<std::ptrdiff_t>(from), x.begin() + static_cast<std::ptrdiff_t>(to));
    if (!tr.track(seg, static_cast<std::uint32_t>(rate), c, why)) return -1.0;
    double A[4][5] = {};
    std::size_t n = 0;
    for (std::size_t i = 0; i < c.frames.size(); ++i) {
        if (!c.frames[i].voiced) continue;
        const double t = double(i * c.hop) / rate;
        const double row[4] = {std::sin(2.0 * kPi * hz * t), std::cos(2.0 * kPi * hz * t), 1.0, t};
        for (int r = 0; r < 4; ++r) {
            for (int k = 0; k < 4; ++k) A[r][k] += row[r] * row[k];
            A[r][4] += row[r] * double(c.frames[i].cents);
        }
        ++n;
    }
    if (n < 40) return -1.0;
    for (int col = 0; col < 4; ++col) {
        int piv = col;
        for (int r = col + 1; r < 4; ++r)
            if (std::fabs(A[r][col]) > std::fabs(A[piv][col])) piv = r;
        for (int k = 0; k < 5; ++k) std::swap(A[col][k], A[piv][k]);
        if (std::fabs(A[col][col]) < 1e-12) return -1.0;
        for (int r = 0; r < 4; ++r) {
            if (r == col) continue;
            const double f = A[r][col] / A[col][col];
            for (int k = col; k < 5; ++k) A[r][k] -= f * A[col][k];
        }
    }
    return std::hypot(A[0][4] / A[0][0], A[1][4] / A[1][1]);
}

inline double rms(const std::vector<float>& x, std::size_t from, std::size_t to) {
    double ms = 0.0;
    for (std::size_t i = from; i < to; ++i) ms += double(x[i]) * double(x[i]);
    return std::sqrt(ms / double(std::max<std::size_t>(1, to - from)));
}

inline double db(double lin) { return 20.0 * std::log10(std::max(lin, 1e-12)); }

// Mean-square energy in 5-10 kHz: two cascaded 4th-order Butterworth edges.
inline double energy_5_10k(const std::vector<float>& in, double rate) {
    std::vector<float> x = in;
    vocalglue::highpass4(x, rate, 5000.0);
    // Low-pass at 10 kHz by subtracting a high-pass at 10 kHz (same filter,
    // so the pair is complementary up to its own phase: good to a dB).
    std::vector<float> y = in;
    vocalglue::highpass4(y, rate, 10000.0);
    double e = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double v = double(x[i]) - double(y[i]);
        e += v * v;
    }
    return e / double(std::max<std::size_t>(1, x.size()));
}

inline void fft(std::vector<std::complex<double>>& a, bool inverse) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double ang = 2.0 * kPi / double(len) * (inverse ? 1.0 : -1.0);
        const std::complex<double> wl = std::polar(1.0, ang);
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w = 1.0;
            for (std::size_t k = 0; k < len / 2; ++k) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    if (inverse)
        for (auto& v : a) v /= double(n);
}

// How far the partials of a voice sit from the vowel's own envelope, in dB
// RMS, after removing the mean (the level is not a formant). The k-th partial
// of `f0` is the peak of an 8192-point Hann spectrum around `centre` within a
// few bins of k*f0; its level is compared with the vowel's analytic envelope
// at k*f0, over partials between 150 Hz and 4.5 kHz whose true level is
// within 30 dB of the strongest. A voice whose formants did not move has the
// same envelope at its own partials: that is formant preservation, with the
// ground truth known exactly instead of estimated (a cepstral estimate of a
// harmonic spectrum depends on where the partials fall, and reads a perfect
// shift several dB off).
inline double formant_error_db(const std::vector<float>& x, std::size_t centre, double f0, const Vowel& vowel,
                               double rate) {
    constexpr std::size_t N = 8192;
    std::vector<std::complex<double>> a(N);
    for (std::size_t i = 0; i < N; ++i) {
        const std::size_t at = centre + i - N / 2;
        const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(N));
        a[i] = (at < x.size() ? double(x[at]) : 0.0) * w;
    }
    fft(a, false);
    const double bin = rate / double(N);
    std::vector<double> diff;
    double strongest = 0.0;
    for (int k = 1; k * f0 < 4500.0; ++k) strongest = std::max(strongest, envelope(vowel, k * f0));
    for (int k = 1; k * f0 <= 4500.0; ++k) {
        const double hz = k * f0;
        if (hz < 150.0 || envelope(vowel, hz) < strongest * 0.0316) continue;
        const auto lo = static_cast<std::size_t>(std::max(1.0, (hz - 3.0 * bin - hz * 0.006) / bin));
        const auto hi = static_cast<std::size_t>((hz + 3.0 * bin + hz * 0.006) / bin);
        double peak = 0.0;
        for (std::size_t i = lo; i <= hi && i < N / 2; ++i) peak = std::max(peak, std::abs(a[i]));
        diff.push_back(20.0 * std::log10(std::max(peak, 1e-12)) - 20.0 * std::log10(envelope(vowel, hz)));
    }
    if (diff.size() < 4) return 99.0;
    double mean = 0.0;
    for (double d : diff) mean += d;
    mean /= double(diff.size());
    double s = 0.0;
    for (double d : diff) s += (d - mean) * (d - mean);
    return std::sqrt(s / double(diff.size()));
}

// The formant_error_db of a shift that carries the formants along with the
// pitch (no preservation): the voice's k-th partial keeps the amplitude of the
// lead's k-th partial, envelope(k * f0_lead), instead of envelope(k * f0_voice).
// Computed from the vowel alone, no audio: what "formants not preserved" would
// score on the same partials, to show how much of the move the shifter undid.
inline double unpreserved_error_db(double f0_lead, double f0_voice, const Vowel& vowel) {
    double strongest = 0.0;
    for (int k = 1; k * f0_voice < 4500.0; ++k) strongest = std::max(strongest, envelope(vowel, k * f0_voice));
    std::vector<double> diff;
    for (int k = 1; k * f0_voice <= 4500.0; ++k) {
        const double hz = k * f0_voice;
        if (hz < 150.0 || envelope(vowel, hz) < strongest * 0.0316) continue;
        diff.push_back(20.0 * std::log10(envelope(vowel, k * f0_lead)) - 20.0 * std::log10(envelope(vowel, hz)));
    }
    if (diff.size() < 4) return 99.0;
    double mean = 0.0;
    for (double d : diff) mean += d;
    mean /= double(diff.size());
    double s = 0.0;
    for (double d : diff) s += (d - mean) * (d - mean);
    return std::sqrt(s / double(diff.size()));
}

// ---- files ---------------------------------------------------------------

inline bool write_wav(const std::string& path, const std::vector<float>& x, double rate) {
    std::filesystem::remove(path);
    WavWriter w;
    if (!w.open(path, static_cast<std::uint32_t>(rate), 1, WavWriter::Format::Float32, 0)) return false;
    return w.write(x.data(), x.size()) && w.close();
}

inline std::string temp_dir(const std::string& name) {
    const auto p = std::filesystem::temp_directory_path() / ("sonora_vg_" + name);
    std::filesystem::remove_all(p);
    std::filesystem::create_directories(p);
    return p.string();
}

// FNV-1a over a file's bytes: the lead must be byte-identical after a run.
inline std::uint64_t file_hash(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return 0;
    std::uint64_t h = 1469598103934665603ull;
    unsigned char buf[65536];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
        for (std::size_t i = 0; i < n; ++i) h = (h ^ buf[i]) * 1099511628211ull;
    std::fclose(f);
    return h;
}

}  // namespace sonora::analyze::vgtest
