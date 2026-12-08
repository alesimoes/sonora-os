// SPDX-License-Identifier: GPL-3.0-or-later
//
// No boost below 60 Hz (ADR-0356 section 9, owner 2026-12-08: the Finisher
// "adds 20, 30 ... 60 Hz"). For every profile of both variants, at the
// defaults and at Amount 100 % / Range 6 dB, with the profile's target and
// with a bass-heavy file-like target, on pink noise and on a bass-light
// mix (the case that provokes the low boost), the applied gain - the
// transfer function of the core, input to output, estimated by averaged
// cross-spectra after the latency - is:
//   - at most kSubTolDb at every frequency from 15 to 60 Hz (cuts allowed);
//   - at most the taper's ceiling, plus the same tolerance, at 70 and 80 Hz.
// kSubTolDb is the estimator's scatter on these lengths (measured 0.02 dB
// on an identity run), not room for a boost.
//
// With a path argument (raw float32 stereo interleaved, 48 kHz) it only
// prints the same table for that programme: the measurement on a private
// mix, never in the tree.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "fin_signals.h"
#include "sonora/finisher/profile.h"
#include "sonora/tonaltrim/fir_applier.h"

using namespace fin_test;

namespace {

constexpr double kSubTolDb = 0.1;
int g_failures = 0;
constexpr double kPi = 3.14159265358979323846;
const double kFreqs[] = {15, 20, 25, 30, 40, 50, 60, 70, 80, 100, 150};

// The H1 estimate |Sxy| / Sxx at f, Hann segments of 2^14 with half overlap,
// from `from` on; y is advanced by `lat` samples.
double transfer_db(const std::vector<float>& x, const std::vector<float>& y, std::size_t lat, std::size_t from,
                   double f) {
    constexpr std::size_t kSeg = 16384;
    std::vector<std::complex<double>> tw(kSeg);
    for (std::size_t n = 0; n < kSeg; ++n) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * n / kSeg);
        tw[n] = std::polar(w, -2.0 * kPi * f * n / kFs);
    }
    std::complex<double> sxy{};
    double sxx = 0.0;
    for (std::size_t at = from; at + kSeg + lat <= y.size(); at += kSeg / 2) {
        std::complex<double> fx{}, fy{};
        for (std::size_t n = 0; n < kSeg; ++n) {
            fx += tw[n] * static_cast<double>(x[at + n]);
            fy += tw[n] * static_cast<double>(y[at + lat + n]);
        }
        sxy += fy * std::conj(fx);
        sxx += std::norm(fx);
    }
    return 20.0 * std::log10(std::abs(sxy) / sxx + 1e-30);
}

// The realised boost the test allows: 0 dB up to 60 Hz; above it the
// log-f position times the Range up to 100 Hz. The bands are clamped to the
// square of that position (config.h, low_boost_ceiling_db), and the FIR's
// smoothing carries part of the 81 Hz band's boost down to 70 Hz, so the
// realised envelope is the linear one.
double ceiling_db(double hz, double range_db) {
    if (hz <= 60.0) return 0.0;
    if (hz >= 100.0) return 99.0;
    return std::log(hz / 60.0) / std::log(100.0 / 60.0) * range_db;
}

// A mix with little low end: pink with the lows carved (a shelf of about
// -12 dB under 120 Hz), so every profile asks for more bass.
Stereo bass_light(double seconds) {
    Stereo x = pink_ms(seconds, -12.0, 0.1);
    shape_band(x, 50.0, 0.7, -0.75);
    shape_band(x, 90.0, 0.7, -0.6);
    return x;
}

// A file-like target that wants much more low end than any profile.
fin::ProfileRt bass_target(fin::ProfileRt p) {
    const fin::BandArray hz = sonora::tonaltrim::band_centres();
    for (std::uint32_t b = 0; b < fin::kBands; ++b) p.target_db[b] = hz[b] < 200.0 ? 6.0 : -3.0;
    p.low_hz = 30.0;
    return p;
}

struct Case {
    const char* name;
    double depth, range;
};

double run_case(fin::Variant v, const fin::Params& params, const Stereo& x, const char* label, bool assert_bars) {
    fin::FinisherCore core;
    if (!core.prepare(kFs, 2, fin::Quality::Live, v)) return 99.0;
    core.set_params(params);
    Stereo y;
    run(core, x, y);
    const std::vector<float> xm = mid_of(x), ym = mid_of(y);
    const std::size_t from = x.l.size() / 2;
    double worst = -99.0;
    std::printf("%-46s", label);
    for (double f : kFreqs) {
        const double g = transfer_db(xm, ym, core.latency(), from, f);
        std::printf(" %6.2f", g);
        if (f <= 80.0) worst = std::max(worst, g - ceiling_db(f, params.range_db));
        if (assert_bars && f <= 80.0 && !(g <= ceiling_db(f, params.range_db) + kSubTolDb)) {
            std::fprintf(stderr, "FAIL %s at %.0f Hz: %+.2f dB, bar <= %+.2f dB\n", label, f, g,
                         ceiling_db(f, params.range_db) + kSubTolDb);
            ++g_failures;
        }
    }
    std::printf("\n");
    return worst;
}

int sweep(const Stereo& x, const char* signal, bool assert_bars) {
    const Case cases[] = {{"defaults", 0.6, 4.0}, {"amount100/range6", 1.0, 6.0}};
    std::printf("%-46s", "Hz");
    for (double f : kFreqs) std::printf(" %6.0f", f);
    std::printf("\n");
    for (fin::Variant v : {fin::Variant::Master, fin::Variant::Track}) {
        for (const auto& prof : fin::factory_profiles(v)) {
            for (const Case& c : cases) {
                for (bool file : {false, true}) {
                    if (file && (v == fin::Variant::Track || !assert_bars)) continue;
                    fin::Params p;
                    p.depth = c.depth;
                    p.range_db = c.range;
                    p.profile = file ? bass_target(prof.rt) : prof.rt;
                    const std::string label = std::string(signal) + " " + prof.id + " " + c.name + (file ? " file" : "");
                    run_case(v, p, x, label.c_str(), assert_bars);
                }
                // The workaround on the installed version: the Low limit.
                for (double low : {80.0, 100.0}) {
                    if (assert_bars || v == fin::Variant::Track) continue;
                    fin::Params p;
                    p.depth = c.depth;
                    p.range_db = c.range;
                    p.low_hz = low;
                    p.profile = prof.rt;
                    const std::string label = std::string(signal) + " " + prof.id + " " + c.name + " low" +
                                              std::to_string(static_cast<int>(low));
                    run_case(v, p, x, label.c_str(), false);
                }
            }
        }
    }
    return 0;
}

// The FIR's guard alone, both geometries, on curves built to defeat it: the
// strongest boosts just above the guard and every fallback round (a boost
// everywhere, which only the last round, no boost at all, holds).
int fir_guard() {
    const fin::BandArray hz = sonora::tonaltrim::band_centres();
    struct Geo {
        std::uint32_t taps, conv;
    };
    for (Geo g : {Geo{256, 512}, Geo{1024, 2048}}) {
        sonora::tonaltrim::FirApplier fir;
        if (!fir.prepare(kFs, g.taps, g.conv, 128) || !fir.limit_low_boost(60.0)) return 1;
        for (int shape = 0; shape < 4; ++shape) {
            fin::BandArray db{};
            for (std::uint32_t b = 0; b < fin::kBands; ++b) {
                if (shape == 0) db[b] = hz[b] > 60.0 && hz[b] < 300.0 ? 8.0 : 0.0;
                if (shape == 1) db[b] = hz[b] > 60.0 ? 8.0 : 0.0;
                if (shape == 2) db[b] = 8.0;
                if (shape == 3) db[b] = (b % 2) ? 8.0 : -8.0;
            }
            fir.set_gains(0, db);
            fir.commit();
            double worst = -99.0;
            for (double f = 0.0; f <= 60.0; f += 48000.0 / g.conv)
                worst = std::max(worst, 20.0 * std::log10(fir.magnitude_at(0, f)));
            std::printf("FIR guard, %u taps, shape %d: peak under 60 Hz %+.4f dB\n", g.taps, shape, worst);
            if (!(worst <= sonora::tonaltrim::kLowGuardTolDb)) {
                std::fprintf(stderr, "FAIL FIR guard %u taps shape %d: %+.4f dB\n", g.taps, shape, worst);
                ++g_failures;
            }
        }
    }
    return 0;
}

bool read_raw(const char* path, Stereo& x) {
    std::ifstream f(path, std::ios::binary);
    std::vector<float> inter;
    float s[2];
    while (f.read(reinterpret_cast<char*>(s), sizeof s)) {
        inter.push_back(s[0]);
        inter.push_back(s[1]);
    }
    if (inter.empty()) return false;
    x = Stereo(inter.size() / 2);
    for (std::size_t i = 0; i < x.l.size(); ++i) {
        x.l[i] = inter[2 * i];
        x.r[i] = inter[2 * i + 1];
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        Stereo x;
        if (!read_raw(argv[1], x)) return 2;
        return sweep(x, "mix", false);
    }
    if (fir_guard() != 0) return 1;
    // Quick (PR CI): the bass-light mix only, the one that asks for bass.
    const double seconds = quick() ? 8.0 : 20.0;
    if (!quick()) sweep(pink_ms(seconds, -12.0, 0.1), "pink", true);
    sweep(bass_light(seconds), "bass-light", true);
    std::printf("finisher sub guard: %d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
