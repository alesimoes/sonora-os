// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/measure/drive.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace sonora::measure {

namespace {

constexpr std::size_t kWindow = 32768;
constexpr double kPi = 3.14159265358979323846;
// Settle 0.6 s (hysteresis and supply time constants), then read one window.
constexpr double kRunSeconds = 1.5;
constexpr double kSettleSeconds = 0.6;

// Amplitude of the sinusoid at exactly f in the window, by projecting the
// Blackman-Harris-weighted samples on it: no bin to centre on, so no
// scalloping, and the 92 dB sidelobe floor is far under any harmonic read.
double amplitude_at(const std::vector<float>& y, std::size_t from, double fs, double f) {
    std::complex<double> acc = 0.0;
    double wsum = 0.0;
    const double step = 2.0 * kPi * f / fs;
    for (std::size_t i = 0; i < kWindow; ++i) {
        const double a = 2.0 * kPi * static_cast<double>(i) / static_cast<double>(kWindow);
        const double w = 0.35875 - 0.48829 * std::cos(a) + 0.14128 * std::cos(2.0 * a) - 0.01168 * std::cos(3.0 * a);
        acc += y[from + i] * w * std::polar(1.0, -step * static_cast<double>(from + i));
        wsum += w;
    }
    return 2.0 * std::abs(acc) / wsum;
}

double db(double v) { return 20.0 * std::log10(v + 1e-20); }

std::unique_ptr<native::Processor> prepared(const DriveRun& run, float drive_db) {
    auto p = run.make();
    for (const auto& kv : run.base) set(*p, kv.first.c_str(), kv.second);
    if (run.quality >= 0) set(*p, "quality", static_cast<float>(run.quality));
    set(*p, run.drive_id.c_str(), drive_db);
    p->prepare(run.fs, 128, 2);
    return p;
}

Chans render_tone(native::Processor& p, const DriveRun& run, double f, double dbfs) {
    return render(p, sine(run.fs, f, dbfs, kRunSeconds, 2));
}

std::size_t settled(const DriveRun& run) { return static_cast<std::size_t>(kSettleSeconds * run.fs); }

}  // namespace

ToneReading read_tone(const std::vector<float>& y, std::size_t from, double fs, double f0) {
    ToneReading r;
    const double h1 = amplitude_at(y, from, fs, f0);
    r.out_dbfs = db(h1);
    r.alias_dbc = alias_dbc(y, from, fs, f0);
    double mean = 0.0;
    for (std::size_t i = 0; i < kWindow; ++i) mean += y[from + i];
    r.dc_dbfs = db(std::fabs(mean / static_cast<double>(kWindow)));
    for (int h = 0; h < kHarmonics; ++h) {
        const double fh = f0 * (h + 2);
        r.harmonic_dbc[h] = fh < 0.49 * fs ? db(amplitude_at(y, from, fs, fh) / h1) : -999.0;
    }
    return r;
}

DriveReading measure_alias(const DriveRun& run, float drive_db) {
    auto p = prepared(run, drive_db);
    const Chans y = render_tone(*p, run, kAliasToneHz, kAliasLevelDbfs);
    DriveReading r;
    r.tone = read_tone(y[0], settled(run), run.fs, kAliasToneHz);
    r.latency = p->latency();
    return r;
}

double measure_level_gain_db(const DriveRun& run, float drive_db) {
    auto p = prepared(run, drive_db);
    const Chans x = sine(run.fs, kLevelToneHz, kLevelDbfs, kRunSeconds, 2);
    const Chans y = render(*p, x);
    const std::size_t from = settled(run), to = from + kWindow;
    // Both RMS windows start at the same frame: the output's lag is the
    // reported latency (under 2 ms), a fraction of the steady tone.
    return to_db(rms(y[0], from, to)) - to_db(rms(x[0], from, to));
}

double measure_small_signal_db(const DriveRun& run, float drive_db, double f_hz) {
    auto p = prepared(run, drive_db);
    const Chans y = render(*p, sine(run.fs, f_hz, -60.0, kRunSeconds, 2));
    return db(amplitude_at(y[0], settled(run), run.fs, f_hz)) + 60.0;
}

}  // namespace sonora::measure
