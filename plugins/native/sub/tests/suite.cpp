// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Sub against plan native-sub section 7: the octave below at the
// requested level, the bass fixture's 25-60 Hz band, zero latency, silence,
// a hot input, and the common checks (denormals, non-finite, zipper, CPU).
#include <cmath>
#include <string>
#include <vector>

#include "sonora/measure/measure.h"
#include "sonora/native/sub.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

constexpr double kPi = 3.14159265358979323846;

// Hann-windowed single-frequency DFT of y[from, from + n): amplitude of the
// component at f (a sine of amplitude a reads a).
double hann_amp(const std::vector<float>& y, double f, double fs, std::size_t from, std::size_t n) {
    double re = 0.0, im = 0.0, wsum = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(n));
        const double ph = 2.0 * kPi * f * static_cast<double>(from + i) / fs;
        re += w * y[from + i] * std::cos(ph);
        im += w * y[from + i] * std::sin(ph);
        wsum += w;
    }
    return 2.0 * std::hypot(re, im) / wsum;
}

// Hann-windowed power summed over [lo, hi] Hz in 0.5 Hz steps.
double band_power(const std::vector<float>& y, double lo, double hi, double fs, std::size_t from, std::size_t n) {
    double p = 0.0;
    for (double f = lo; f <= hi; f += 0.5) {
        const double a = hann_amp(y, f, fs, from, n);
        p += a * a;
    }
    return p;
}

// Notes E1-A1 as additive saw partials (1/k) at or above 65 Hz: an ideal
// high-pass, so nothing below 65 Hz exists, and no aliasing.
Chans bass_fixture(double fs, double note_seconds) {
    const double notes[] = {41.2034, 46.2493, 48.9994, 55.0};
    const auto per = static_cast<std::size_t>(note_seconds * fs);
    std::vector<float> m(per * 4, 0.0f);
    for (std::size_t n = 0; n < 4; ++n) {
        const double f0 = notes[n];
        for (int k = 1; k * f0 < 3000.0; ++k) {
            if (k * f0 < 65.0) continue;
            for (std::size_t i = 0; i < per; ++i) {
                const double t = static_cast<double>(i) / fs;
                m[n * per + i] += static_cast<float>(0.5 / k * std::sin(2.0 * kPi * k * f0 * t));
            }
        }
        const auto fade = static_cast<std::size_t>(0.005 * fs);
        for (std::size_t i = 0; i < fade; ++i) {
            const auto g = static_cast<float>(0.5 - 0.5 * std::cos(kPi * static_cast<double>(i) / fade));
            m[n * per + i] *= g;
            m[n * per + per - 1 - i] *= g;
        }
    }
    return {m, m};
}

void octave_tracking(Suite& s) {
    for (double fs : measure::kRates) {
        auto p = s.make();
        measure::apply(*p, {{"amount", 0.0f}, {"lowpass", 120.0f}, {"mix", 100.0f}});
        p->prepare(fs, 128, 2);
        const Chans x = measure::sine(fs, 82.0, -12.0, 2.5);
        const Chans y = measure::render(*p, x);
        const auto from = static_cast<std::size_t>(0.8 * fs), n = static_cast<std::size_t>(1.0 * fs);
        const double a41 = hann_amp(y[0], 41.0, fs, from, n);
        const double a123 = hann_amp(y[0], 123.0, fs, from, n);
        const double lp = 1.0 / std::sqrt(1.0 + std::pow(41.0 / 120.0, 8.0));
        const double want = std::pow(10.0, -12.0 / 20.0) * lp;
        const std::string tag = " at " + std::to_string(static_cast<int>(fs)) + " Hz";
        s.check_le("octave: |41 Hz level - expected|, 82 Hz in at -12 dBFS, Amount 0 dB" + tag,
                   std::fabs(measure::to_db(a41 / want)), s.bar("sub.level_db"), "dB",
                   "measured " + std::to_string(measure::to_db(a41)) + " dBFS");
        s.check_le("octave: 123 Hz product relative to the 41 Hz sub" + tag, measure::to_db(a123 / a41),
                   s.bar("sub.product_dbc"), "dBc");
    }
}

void bass_band(Suite& s) {
    for (double fs : measure::kRates) {
        const Chans x = bass_fixture(fs, 0.6);
        auto p = s.make();
        measure::apply(*p, {{"amount", -6.0f}});
        p->prepare(fs, 128, 2);
        const Chans y = measure::render(*p, x);
        const std::size_t n = x[0].size();
        const double lo_in = band_power(x[0], 25.0, 60.0, fs, 0, n);
        const double lo_out = band_power(y[0], 25.0, 60.0, fs, 0, n);
        const double hi_in = band_power(x[0], 60.0, 120.0, fs, 0, n);
        const double hi_out = band_power(y[0], 60.0, 120.0, fs, 0, n);
        const std::string tag = " at " + std::to_string(static_cast<int>(fs)) + " Hz";
        const double rise = 10.0 * std::log10((lo_out + 1e-30) / (lo_in + 1e-30));
        // check(): the rise is a lower bound, so held with pass = rise >= bar.
        s.check("bass: 25-60 Hz band rise, Amount -6 dB" + tag, rise, s.bar("sub.band_rise_db"),
                rise >= s.bar("sub.band_rise_db"), "dB");
        s.check_le("bass: |60-120 Hz band change|" + tag, std::fabs(10.0 * std::log10(hi_out / hi_in)),
                   s.bar("sub.upper_band_db"), "dB");
    }
}

void silence_and_hot(Suite& s) {
    const double fs = 48000.0;
    {
        auto p = s.make();
        p->prepare(fs, 128, 2);
        const Chans y = measure::render(*p, measure::silence(fs, 0.5));
        std::size_t bad = 0;
        for (const auto& ch : y) for (float v : ch) bad += v != 0.0f;
        s.check_le("silence in, silence out: nonzero samples", static_cast<double>(bad), 0.0, "samples");
    }
    {
        auto p = s.make();
        p->prepare(fs, 128, 2);
        const Chans x = measure::concat({measure::sine(fs, 82.0, -12.0, 0.6), measure::silence(fs, 1.0)});
        const Chans y = measure::render(*p, x);
        // Lock lost within 1.5 sub periods, 20 ms fade; 0.15 s is generous.
        const auto from = static_cast<std::size_t>((0.6 + 0.15) * fs);
        std::size_t bad = 0;
        for (const auto& ch : y) for (std::size_t i = from; i < ch.size(); ++i) bad += ch[i] != 0.0f;
        s.check_le("sub tail ends: nonzero samples 150 ms after the note", static_cast<double>(bad), 0.0,
                   "samples");
    }
    {
        auto p = s.make();
        p->prepare(fs, 128, 2);
        Chans x = measure::sine(fs, 82.0, 12.0, 1.0);
        for (auto& ch : x) for (float& v : ch) v = v >= 0.0f ? 4.0f : -4.0f;
        const Chans y = measure::render(*p, x);
        bool finite = true;
        for (const auto& ch : y) for (float v : ch) finite = finite && std::isfinite(v);
        s.check_le("hot input (+12 dBFS square) stays bounded: peak", measure::peak(y[0]),
                   s.bar("sub.hot_peak_max"), "linear", finite ? "finite" : "NON-FINITE");
        if (!finite) s.fail("hot input produced a non-finite sample");
    }
}

// A hit every 0.5 s: a sine falling 180 -> 90 Hz, 60 ms decay, so almost
// nothing of it is under 60 Hz and the rise there is the sub's.
Chans kick_fixture(double fs, double level_dbfs, int hits) {
    const auto per = static_cast<std::size_t>(0.5 * fs);
    std::vector<float> m(per * static_cast<std::size_t>(hits), 0.0f);
    const double a = std::pow(10.0, level_dbfs / 20.0);
    for (int h = 0; h < hits; ++h) {
        double ph = 0.0;
        for (std::size_t i = 0; i + per / 4 < per; ++i) {
            const double t = static_cast<double>(i) / fs;
            ph += 2.0 * kPi * (90.0 + 90.0 * std::exp(-t / 0.02)) / fs;
            m[static_cast<std::size_t>(h) * per + per / 4 + i] = static_cast<float>(a * std::exp(-t / 0.06) * std::sin(ph));
        }
    }
    return {m, m};
}

double low_rise_db(Suite& s, const Chans& x, double fs, float mode) {
    auto p = s.make();
    measure::apply(*p, {{"mode", mode}, {"amount", 0.0f}, {"kick_decay", 250.0f}});
    p->prepare(fs, 128, 2);
    const Chans y = measure::render(*p, x);
    const std::size_t n = x[0].size();
    return 10.0 * std::log10((band_power(y[0], 25.0, 60.0, fs, 0, n) + 1e-30) /
                             (band_power(x[0], 25.0, 60.0, fs, 0, n) + 1e-30));
}

std::size_t nonzero(const std::vector<float>& y, std::size_t from, std::size_t to) {
    std::size_t n = 0;
    for (std::size_t i = from; i < to && i < y.size(); ++i) n += y[i] != 0.0f;
    return n;
}

void kick_mode(Suite& s) {
    for (double fs : measure::kRates) {
        const std::string tag = " at " + std::to_string(static_cast<int>(fs)) + " Hz";
        const double rise = low_rise_db(s, kick_fixture(fs, -3.0, 4), fs, 1.0f);
        s.check("kick: 25-60 Hz band rise, Amount 0 dB" + tag, rise, s.bar("sub.kick_rise_db"),
                rise >= s.bar("sub.kick_rise_db"), "dB");
        // The sub alone, at the hit's own level: it sounds after a hit, ends with its decay, and
        // bleed under the threshold never starts it.
        auto p = s.make();
        measure::apply(*p, {{"mode", 1.0f}, {"listen", 1.0f}, {"amount", 0.0f}, {"kick_decay", 100.0f}});
        p->prepare(fs, 128, 2);
        const Chans y = measure::render(*p, kick_fixture(fs, -3.0, 1));
        const auto hit = static_cast<std::size_t>(0.125 * fs);
        s.check("kick: the sub sounds after a hit, peak" + tag, measure::peak(y[0]), 0.1,
                measure::peak(y[0]) > 0.1, "linear");
        s.check_le("kick: nonzero samples before the hit" + tag, static_cast<double>(nonzero(y[0], 0, hit)), 0.0,
                   "samples");
        s.check_le("kick: nonzero samples 200 ms after a 100 ms decay" + tag,
                   static_cast<double>(nonzero(y[0], hit + static_cast<std::size_t>(0.2 * fs), y[0].size())), 0.0,
                   "samples");
        p->reset();
        const Chans q = measure::render(*p, kick_fixture(fs, -50.0, 1));
        s.check_le("kick: nonzero samples from a -50 dBFS hit" + tag,
                   static_cast<double>(nonzero(q[0], 0, q[0].size())), 0.0, "samples");
    }
}

// The kick's own controls move nothing in the tracked mode the common sweep
// runs, so they are swept here over the tail of one hit, the sub alone: a full
// range up and down in 200 ms, from 50 ms after the hit (past its own onset).
void kick_zipper(Suite& s) {
    const double fs = 48000.0;
    const auto hit = static_cast<std::size_t>(0.125 * fs);
    const std::size_t start = hit + static_cast<std::size_t>(0.05 * fs), span = static_cast<std::size_t>(0.2 * fs);
    for (const char* id : {"kick_freq", "kick_decay"}) {
        auto p = s.make();
        measure::apply(*p, {{"mode", 1.0f}, {"listen", 1.0f}, {"amount", 0.0f}, {"kick_decay", 400.0f}});
        p->prepare(fs, 128, 2);
        const std::uint32_t idx = measure::param_index(*p, id);
        const native::ParamInfo& info = p->descriptor().params[idx];
        std::vector<measure::Event> ev;
        for (std::size_t f = start; f < start + span; f += 128) {
            const double t = static_cast<double>(f - start) / static_cast<double>(span);
            const double n = t < 0.5 ? 2.0 * t : 2.0 - 2.0 * t;
            ev.push_back({f, idx, static_cast<float>(native::from_normalized(info, n))});
        }
        const Chans y = measure::render(*p, kick_fixture(fs, -3.0, 1), ev);
        const double residue = measure::hf_residue_peak(y[0], fs, start);
        s.check("kick: the tail sounds under the sweep of '" + std::string(id) + "', peak",
                measure::peak(y[0], start, start + span), 0.01, measure::peak(y[0], start, start + span) > 0.01,
                "linear");
        s.check_le("zipper, kick: full-range sweep of '" + std::string(id) + "', HF residue peak",
                   measure::to_db(residue), s.bar("zipper_dbfs"), "dBFS");
    }
}

}  // namespace

measure::Config sub_golden_config() { return {{"amount", -6.0f}, {"lowpass", 80.0f}, {"mix", 100.0f}}; }

int sub(const measure::Args& args) {
    Suite s("sub", [] { return make_sub(); }, args);
    octave_tracking(s);
    bass_band(s);
    silence_and_hot(s);
    kick_mode(s);
    kick_zipper(s);
    const Config golden = sub_golden_config();
    measure::check_latency(s, {{"normal", {}}, {"tight", {{"range", 0.0f}}}, {"wide", {{"range", 2.0f}}}});
    // Listen plays the sub alone: no delayed copy of the input to correlate.
    for (double fs : measure::kRates) {
        auto p = s.make();
        measure::apply(*p, {{"listen", 1.0f}});
        p->prepare(fs, 128, 2);
        s.check("latency, listen: reported", static_cast<double>(p->latency()), 0.0, p->latency() == 0, "samples");
        measure::apply(*p, {{"mode", 1.0f}});
        p->prepare(fs, 128, 2);
        s.check("latency, kick: reported", static_cast<double>(p->latency()), 0.0, p->latency() == 0, "samples");
    }
    measure::check_nonfinite(s, golden);
    measure::check_reset(s, golden);
    measure::check_denormals(s, golden);
    measure::check_zipper(s, golden, " (100 Hz tone, tracked)");
    measure::check_golden(s, golden);
    measure::check_cpu(s, golden, "");
    return s.finish();
}

}  // namespace sonora::native::suites
