// SPDX-License-Identifier: GPL-3.0-or-later
//
// The `gtr`, `gtr_di` and `amp` generators of brain/research/
// sync-tracks-guitar.md 8.1: six extended Karplus-Strong strings (Karplus
// and Strong 1983; Jaffe and Smith 1983) with whole-frame delays, a pick
// that rests on the string for 6 ms before it releases, hum and hiss before
// the amplifier, and a two-stage tanh amplifier at four times the rate with
// a cabinet after it. Every event time is a whole frame and is the truth.
// SplitMix64 only (sync_synth.h), so the MSVC job sees the same signals.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "sync_synth.h"

namespace sync_gtr {

using sync_synth::kPi;
using sync_synth::kRate;
using sync_synth::Rng;

constexpr double kOpen[6] = {82.41, 110.0, 146.83, 196.0, 246.94, 329.63};  // E2 A2 D3 G3 B3 E4

enum class Ev { pick, legato, stop };

struct GtrEvent {
    std::int64_t t = 0;  // whole frames: the truth
    int string = 0;      // 0 = low E
    Ev kind = Ev::pick;
    int fret = 0;
    double vel = 1.0;    // 0..1: the pick noise's brightness and level
    bool muted = false;  // palm mute: -60 dB in 0.25 s, loop low-pass at 1.2 kHz
    double vibrato = 0.0;  // cents of a 5.5 Hz vibrato on this note
    double bend = 0.0;     // semitones reached 120 ms after the event
};

struct GtrPart {
    std::vector<GtrEvent> ev;
    bool drop_d = false;
};

// One string's loop. The read position is fractional only under vibrato and
// bends (linear interpolation, 8.1); otherwise whole frames.
struct StringVoice {
    std::vector<double> line;
    std::size_t w = 0;
    double lp = 0.0, open_hz = 82.41;
    double hz = 82.41, base_hz = 82.41;
    double gain = 0.0, coef = 0.0;
    double vib = 0.0, bend = 0.0;
    std::int64_t note_t = 0;
    bool muted = false;

    StringVoice() : line(4096, 0.0) {}

    void tune(double f, bool mute) {
        hz = f;
        muted = mute;
        const double t60 = mute ? 0.25 : 4.0;
        gain = std::pow(10.0, -3.0 / (t60 * f));
        const double fc = mute ? 1200.0 : 6000.0;
        coef = std::exp(-2.0 * kPi * fc / kRate);
    }

    double delay_at(std::int64_t i) const {
        double f = base_hz;
        const double age = double(i - note_t) / kRate;
        if (bend != 0.0) f *= std::pow(2.0, bend * std::min(1.0, age / 0.12) / 12.0);
        if (vib != 0.0) f *= std::pow(2.0, vib * std::sin(2.0 * kPi * 5.5 * age) / 1200.0);
        return (vib != 0.0 || bend != 0.0) ? kRate / f : std::round(kRate / f);
    }

    double step(std::int64_t i, double loop_gain) {
        const double d = delay_at(i);
        const double rp = double(w) + double(line.size()) - d;
        const std::size_t i0 = std::size_t(std::floor(rp)) % line.size();
        const double fr = rp - std::floor(rp);
        const double out = (1.0 - fr) * line[i0] + fr * line[(i0 + 1) % line.size()];
        lp = (1.0 - coef) * out + coef * lp;
        line[w] = loop_gain * lp;
        w = (w + 1) % line.size();
        return out;
    }

    // A pick: the delay line refilled with noise low-passed by the velocity
    // and comb-filtered for a pick at 1/7 of the string.
    void excite(Rng& g, double vel) {
        const std::size_t len = std::size_t(std::round(kRate / base_hz));
        const double fc = 1500.0 + 3500.0 * vel;
        const double c = std::exp(-2.0 * kPi * fc / kRate);
        std::vector<double> n(len);
        double s = 0.0;
        for (double& v : n) v = s = (1.0 - c) * g.symmetric() + c * s;
        const std::size_t comb = std::max<std::size_t>(1, len / 7);
        for (std::size_t k = 0; k < len; ++k) {
            const double v = n[k] - (k >= comb ? n[k - comb] : 0.0);
            line[(w + line.size() - len + k) % line.size()] = 1.5 * vel * v;
        }
        lp = 0.0;
    }
};

inline double fret_hz(const GtrPart& p, int s, int fret) {
    const double open = (p.drop_d && s == 0) ? 73.42 : kOpen[s];
    return open * std::pow(2.0, fret / 12.0);
}

// The strings' sum, plus hum (50 or 60 Hz, harmonics 2 to 40 at h^-0.7) and
// white hiss, at the DI (8.1: -55 and -75 dBFS).
inline std::vector<float> gtr_di(const GtrPart& p, double seconds, std::uint64_t seed, double hum_db = -55.0,
                                 bool hum60 = false, double hiss_db = -75.0) {
    const std::int64_t n = std::int64_t(seconds * kRate);
    std::vector<double> y(static_cast<std::size_t>(n), 0.0);
    Rng g(seed);
    for (int s = 0; s < 6; ++s) {
        std::vector<GtrEvent> ev;
        for (const auto& e : p.ev)
            if (e.string == s) ev.push_back(e);
        std::sort(ev.begin(), ev.end(), [](const GtrEvent& a, const GtrEvent& b) { return a.t < b.t; });
        if (ev.empty()) continue;
        StringVoice v;
        v.base_hz = fret_hz(p, s, 0);
        v.tune(v.base_hz, false);
        v.gain = 0.0;
        std::size_t k = 0;
        bool stopped = true;
        for (std::int64_t i = 0; i < n; ++i) {
            while (k < ev.size() && ev[k].t <= i) {
                const GtrEvent& e = ev[k++];
                if (e.kind == Ev::stop) {
                    stopped = true;
                    continue;
                }
                v.base_hz = fret_hz(p, s, e.fret);
                v.tune(v.base_hz, e.muted);
                v.vib = e.vibrato;
                v.bend = e.bend;
                v.note_t = e.t;
                stopped = false;
                if (e.kind == Ev::pick) {
                    v.excite(g, e.vel);
                    // 2 ms of pick noise high-passed at 2 kHz, about 20 dB under the string's peak
                    double hp_prev = 0.0, hp = 0.0;
                    const double a = std::exp(-2.0 * kPi * 2000.0 / kRate);
                    for (std::int64_t j = 0; j < std::int64_t(0.002 * kRate) && e.t + j < n; ++j) {
                        const double w = g.symmetric();
                        hp = a * (hp + w - hp_prev);
                        hp_prev = w;
                        y[std::size_t(e.t + j)] += 0.06 * e.vel * hp;
                    }
                }
            }
            // Revision 2 (sync-tracks-guitar.md 0.7): the pick stops the
            // string. Its output ramps to -20 dB (raised cosine) over the 3 ms
            // before the pick, whatever the pitch, then excite() refills the
            // line. The old 0.6 loop gain for 6 ms was half a pass on the low
            // E (a 2 dB dip) and nothing under high gain.
            double ramp = 1.0;
            const std::int64_t rl = std::int64_t(0.003 * kRate);
            if (!stopped && k < ev.size() && ev[k].kind == Ev::pick && ev[k].t - i <= rl) {
                const double u = double(ev[k].t - i) / double(rl);  // 1 -> 0 at the pick
                ramp = 0.1 + 0.9 * (0.5 - 0.5 * std::cos(kPi * u));
            }
            const double lg = stopped ? 0.5 : v.gain;
            y[std::size_t(i)] += ramp * v.step(i, lg);
        }
    }
    const double base = hum60 ? 60.0 : 50.0;
    double hsum = 0.0;
    for (int h = 1; h <= 40; ++h) hsum += std::pow(double(h), -1.4);
    const double hum_amp = std::pow(10.0, hum_db / 20.0) * std::sqrt(2.0 / hsum);
    const double hiss = std::pow(10.0, hiss_db / 20.0) * std::sqrt(3.0);
    // One hum period is a whole number of frames at 48 kHz (960 or 800).
    const std::size_t period = std::size_t(std::llround(kRate / base));
    std::vector<double> cycle(period, 0.0);
    for (std::size_t i = 0; i < period; ++i)
        for (int h = 1; h <= 40; ++h)
            cycle[i] += std::pow(double(h), -0.7) * std::sin(2.0 * kPi * base * h * double(i) / kRate + 0.3 * h);
    std::vector<float> out(static_cast<std::size_t>(n));
    for (std::int64_t i = 0; i < n; ++i)
        out[std::size_t(i)] = float(1.0 * y[std::size_t(i)] + hum_amp * cycle[std::size_t(i) % period] + hiss * g.symmetric());
    return out;
}

// RBJ cookbook biquads (direct form I).
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    double run(double x) {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1, x1 = x, y2 = y1, y1 = y;
        return y;
    }
    static Biquad make(double b0, double b1, double b2, double a0, double a1, double a2) {
        Biquad q;
        q.b0 = b0 / a0, q.b1 = b1 / a0, q.b2 = b2 / a0, q.a1 = a1 / a0, q.a2 = a2 / a0;
        return q;
    }
    static Biquad highpass(double f, double fs, double Q = 0.7071) {
        const double w = 2 * kPi * f / fs, al = std::sin(w) / (2 * Q), c = std::cos(w);
        return make((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    static Biquad lowpass(double f, double fs, double Q = 0.7071) {
        const double w = 2 * kPi * f / fs, al = std::sin(w) / (2 * Q), c = std::cos(w);
        return make((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    static Biquad peak(double f, double fs, double db, double Q = 1.0) {
        const double A = std::pow(10.0, db / 40.0), w = 2 * kPi * f / fs, al = std::sin(w) / (2 * Q), c = std::cos(w);
        return make(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
};

// The fixed 4x interpolation table: a Blackman-windowed sinc at a quarter of
// the band (Blackman's side lobes sit near -74 dB, past the 60 dB asked).
inline const std::vector<double>& os_table() {
    static const std::vector<double> h = [] {
        const int taps = 96;
        std::vector<double> v(static_cast<std::size_t>(taps));
        for (int i = 0; i < taps; ++i) {
            const double m = i - (taps - 1) / 2.0, x = m / 4.0;
            const double sinc = std::fabs(x) < 1e-12 ? 1.0 : std::sin(kPi * x) / (kPi * x);
            const double w = 0.42 - 0.5 * std::cos(2 * kPi * i / (taps - 1)) + 0.08 * std::cos(4 * kPi * i / (taps - 1));
            v[std::size_t(i)] = sinc * w;
        }
        return v;
    }();
    return h;
}

struct AmpOptions {
    double gain = 80.0;          // clean 2, crunch 12, high 80
    std::int64_t latency = 0;    // whole frames
    // 0.7: before the amplifier, keyed on the DI (2 ms look-ahead): open
    // above the DI's idle RMS + 12 dB, closed 80 ms after falling under + 6 dB.
    bool gate = false;
    double scale = 0.0;          // > 0: a fixed output gain instead of the -6 dBFS peak normalisation
};

// The DI's idle RMS: the 5th percentile of its 10 ms RMS.
inline double di_idle_rms(const std::vector<float>& di) {
    const std::size_t w = std::size_t(0.010 * kRate);
    std::vector<double> r;
    for (std::size_t i = 0; i + w <= di.size(); i += w) {
        double s = 0.0;
        for (std::size_t j = i; j < i + w; ++j) s += double(di[j]) * di[j];
        r.push_back(std::sqrt(s / double(w)));
    }
    if (r.empty()) return 0.0;
    std::nth_element(r.begin(), r.begin() + std::ptrdiff_t(r.size() / 20), r.end());
    return r[r.size() / 20];
}

inline std::vector<float> gate_di(const std::vector<float>& di) {
    const double idle = di_idle_rms(di), on = 4.0 * idle, off = 2.0 * idle;
    const std::int64_t n = std::int64_t(di.size()), ahead = std::int64_t(0.002 * kRate), hold = std::int64_t(0.080 * kRate);
    const double a = std::exp(-1.0 / (0.002 * kRate)), step = 1.0 / (0.002 * kRate);
    std::vector<float> out(di.size());
    double p = 0.0, g = 0.0;
    std::int64_t under = hold;
    bool open = false;
    for (std::int64_t i = -ahead; i < n; ++i) {
        const std::int64_t k = i + ahead;
        const double x = k < n ? di[std::size_t(k)] : 0.0;
        p = a * p + (1.0 - a) * x * x;
        const double env = std::sqrt(p);
        if (env > on) open = true, under = 0;
        else if (env < off && ++under >= hold) open = false;
        if (i < 0) continue;
        g = open ? std::min(1.0, g + step) : std::max(0.0, g - step);
        out[std::size_t(i)] = float(g * di[std::size_t(i)]);
    }
    return out;
}

inline std::vector<float> amp(const std::vector<float>& di_in, const AmpOptions& o) {
    const std::vector<float> di = o.gate ? gate_di(di_in) : di_in;
    const std::size_t n = di.size();
    const auto& h = os_table();
    const int taps = int(h.size());
    Biquad hp = Biquad::highpass(100.0, kRate);
    std::vector<double> in(n);
    for (std::size_t i = 0; i < n; ++i) in[i] = o.gain * hp.run(di[i]);
    // up 4x (zero stuffing, gain 4 folded into the table's unit-dc sum), the
    // two stages, down 4x with the same table.
    double hsum = 0.0;
    for (double v : h) hsum += v;
    const std::size_t m = 4 * n;
    std::vector<double> up(m, 0.0);
    const bool second = o.gain >= 40.0;
    for (std::size_t j = 0; j < m; ++j) {
        double s = 0.0;
        for (int k = int(j % 4); k < taps; k += 4) {
            const std::int64_t src = (std::int64_t(j) - k) / 4;
            if ((std::int64_t(j) - k) % 4 == 0 && src >= 0 && src < std::int64_t(n)) s += h[std::size_t(k)] * in[std::size_t(src)];
        }
        s *= 4.0 / hsum;
        double y = std::tanh(s + 0.1) - std::tanh(0.1);
        if (second) y = std::tanh(4.0 * y);
        up[j] = y;
    }
    std::vector<double> out(n, 0.0);
    const int delay = (taps - 1) / 4;  // two passes of (taps-1)/2 at 4x = (taps-1)/4 base frames, rounded
    for (std::size_t i = 0; i < n; ++i) {
        const std::int64_t j = std::int64_t(i + std::size_t(delay)) * 4 + 2;  // compensate the fractional part
        double s = 0.0;
        for (int k = 0; k < taps; ++k) {
            const std::int64_t q = j - k;
            if (q >= 0 && q < std::int64_t(m)) s += h[std::size_t(k)] * up[std::size_t(q)];
        }
        out[i] = s / hsum;
    }
    Biquad c1 = Biquad::highpass(80.0, kRate), c2 = Biquad::peak(2500.0, kRate, 4.0), c3 = Biquad::lowpass(5000.0, kRate);
    double peak = 0.0;
    for (double& v : out) {
        v = c3.run(c2.run(c1.run(v)));
        peak = std::max(peak, std::fabs(v));
    }
    const double scale = o.scale > 0.0 ? o.scale : peak > 0.0 ? 0.5 / peak : 1.0;
    std::vector<float> r(n, 0.0f);
    for (std::size_t i = 0; i < n; ++i) {
        const double v = out[i] * scale;
        const std::size_t d = i + std::size_t(o.latency);
        if (d < n) r[d] = float(v);
    }
    return r;
}

// The high-gain setting (0.7): hum -85 and hiss -100 dBFS at the DI, so the
// amplifier idles 25 to 40 dB under the playing (GG5).
inline std::vector<float> high_gain(const GtrPart& p, double seconds, std::uint64_t seed, AmpOptions o = AmpOptions{}) {
    return amp(gtr_di(p, seconds, seed, -85.0, false, -100.0), o);
}

// ---- part builders: the truth is each head's time ----

// Palm-muted eighths on the low E (G1a, G2): one pick per note time.
inline GtrPart chugs(const sync_synth::Notes& notes, std::uint64_t seed) {
    GtrPart p;
    Rng g(seed);
    for (const auto& n : notes) {
        GtrEvent e;
        e.t = std::int64_t(n.at());
        e.string = 0;
        e.fret = 0;
        e.muted = true;
        e.vel = std::clamp(0.8 * n.level * std::pow(10.0, 3.0 * g.symmetric() / 20.0), 0.2, 1.0);
        p.ev.push_back(e);
    }
    return p;
}

struct Grip {
    int fret[6];  // -1: not played
};

// Open chords Em G D A C (G1c), and power-chord fifths (G1b).
inline const Grip& open_grip(int k) {
    static const Grip g[5] = {{{0, 2, 2, 0, 0, 0}}, {{3, 2, 0, 0, 0, 3}}, {{-1, -1, 0, 2, 3, 2}},
                              {{-1, 0, 2, 2, 2, 0}}, {{-1, 3, 2, 0, 1, 0}}};
    return g[std::size_t(std::abs(k)) % 5];
}
inline Grip power_grip(int k) {
    static const int root[5] = {0, 3, 5, 8, 10};  // E5 G5 A5 C5 D5 on the low E
    const int r = root[std::size_t(std::abs(k)) % 5];
    return Grip{{r, r + 2, r + 2, -1, -1, -1}};
}

// A strum over a grip: picks at t + spread * i / (n - 1) +-15 %, down or up.
inline void strum(GtrPart& p, const Grip& gr, std::int64_t t, double spread_frames, bool down, double vel, bool muted,
                  Rng& g) {
    std::vector<int> s;
    for (int k = 0; k < 6; ++k)
        if (gr.fret[k] >= 0) s.push_back(k);
    if (!down) std::reverse(s.begin(), s.end());
    const int n = int(s.size());
    for (int i = 0; i < n; ++i) {
        double d = n > 1 ? spread_frames * i / (n - 1) : 0.0;
        if (i > 0 && i < n - 1) d *= 1.0 + 0.15 * g.symmetric();
        GtrEvent e;
        e.t = t + std::int64_t(std::round(d));
        e.string = s[std::size_t(i)];
        e.fret = gr.fret[s[std::size_t(i)]];
        e.vel = std::clamp(vel * std::pow(10.0, 3.0 * g.symmetric() / 20.0), 0.2, 1.0);
        e.muted = muted;
        p.ev.push_back(e);
    }
}

// Chords, one per note: `power` two-string fifths, else open grips; strings
// left ringing into the next chord unless the next grip replays them.
// `release_ms` (0.7; < 0: 30 in power parts, else 0): every string of the
// previous chord is stopped that long before the next, as a fretting hand
// that lets go to move does.
inline GtrPart chords(const sync_synth::Notes& notes, bool power, double spread_ms, std::uint64_t seed,
                      bool alternate = true, double release_ms = -1.0) {
    GtrPart p;
    Rng g(seed);
    if (release_ms < 0.0) release_ms = power ? 30.0 : 0.0;
    for (std::size_t k = 0; k < notes.size(); ++k) {
        const Grip gr = power ? power_grip(notes[k].pitch) : open_grip(notes[k].pitch);
        if (k > 0 && release_ms > 0.0) {
            const Grip prev = power ? power_grip(notes[k - 1].pitch) : open_grip(notes[k - 1].pitch);
            const std::int64_t at = std::int64_t(notes[k].at()) - std::int64_t(std::lround(release_ms * kRate / 1000.0));
            for (int st = 0; st < 6; ++st)
                if (prev.fret[st] >= 0 && at > std::int64_t(notes[k - 1].at())) {
                    GtrEvent e;
                    e.t = at;
                    e.string = st;
                    e.kind = Ev::stop;
                    p.ev.push_back(e);
                }
        }
        strum(p, gr, std::int64_t(notes[k].at()), spread_ms * kRate / 1000.0, !alternate || k % 2 == 0, 0.8 * notes[k].level,
              false, g);
    }
    return p;
}

// The riff generator, corrected (sync-tracks-guitar.md 00.7, G1b): each
// chord is picked two to four times before it changes, so the re-pick row
// is not empty; as first written every pick changed the chord.
inline sync_synth::Notes repick_runs(sync_synth::Notes n, std::uint64_t seed) {
    Rng g(seed);
    int chord = 0;
    std::size_t left = 0;
    for (auto& x : n) {
        if (left == 0) {
            ++chord;
            left = 2 + std::size_t(g.uniform() * 3.0) % 3;
        }
        x.pitch = chord;
        --left;
    }
    return n;
}

}  // namespace sync_gtr
