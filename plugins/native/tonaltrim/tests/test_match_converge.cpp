// SPDX-License-Identifier: GPL-3.0-or-later
//
// Match mode end to end, through the processor as a host drives it (ADR-0385
// amendment 1): does the track's long-term spectrum actually arrive at the
// target? Scored with the owner's own metric, the one of tools/timbre_match.py:
// Welch (32768), every one of the 598 points smoothed over max(1/48 octave,
// 20 Hz), both curves normalised to mean POWER over the band = 0 dB, error =
// target - measured. The bar is on that error smoothed over 1/6 octave (songs
// differ 2-3 dB point by point between themselves): mean <= 1 dB, max <= 3 dB.
//
// What the first Match tests could not see, and these pin:
//   T1  sub-octave features of the TRACK (notches, ripple, a few tones) against
//       a smooth target with a tilt, a bump and an arbitrary level: reached;
//       never worse than the unprocessed track at any moment; mono too.
//   R18 a 16 dB hole is filled with match_range 18.
//   T2  a track that alternates two spectra every second, with the owner's
//       match_average = 1 s: not a moving EQ; flat, then one held filter.
//   T3  a state saved after the hold makes a new instance start converged.
//   T4  a target whose weights are all 0.35 cannot meet the bar (documented).
// Signals are periodic multisines: their long-term spectrum is exact.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "signals.h"
#include "sonora/dsp/fft.h"
#include "sonora/native/state.h"
#include "sonora/native/tonaltrim.h"

using namespace sonora::native;
using namespace sonora::native::tonaltrim_params;
namespace fs = std::filesystem;

namespace {

constexpr double kFs = 48000.0;
constexpr std::uint32_t kBlock = 256;
constexpr std::uint32_t kPeriod = 1u << 17;  // 2.73 s
constexpr std::uint32_t kWelch = 32768;
constexpr double kLo = 80.0, kHi = 6000.0;
constexpr double kSmoothBarDb = 1.0, kSmoothMaxDb = 3.0;
// in and out are measured over the same stretch of the same signal: what is
// left is the estimator's own scatter between two windows 4096 samples apart.
constexpr double kNeverWorseSlackDb = 0.25;

using Chans = std::vector<std::vector<float>>;
using Curve = std::function<double(double)>;

std::vector<double> grid() {
    const int n = static_cast<int>(std::log2(kHi / kLo) * 96.0) + 1;  // GRID of timbre_match.py
    std::vector<double> hz(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) hz[static_cast<std::size_t>(i)] = kLo * std::pow(kHi / kLo, static_cast<double>(i) / (n - 1));
    return hz;
}

double gauss(double f, double fc, double sigma_oct) {
    const double x = std::log2(f / fc) / sigma_oct;
    return std::exp(-0.5 * x * x);
}

// One period of a multisine whose power at f is `power(f)` (20 Hz .. 20 kHz),
// random phases, plus `tones`: lines carrying as much power as the 20 Hz
// around them (the point reads 3 dB more). Not scaled.
std::vector<double> multisine(const Curve& power, std::uint64_t seed, const std::vector<double>& tones = {}) {
    sonora::dsp::RealFft fft;
    fft.prepare(kPeriod);
    std::vector<std::complex<double>> spec(kPeriod / 2 + 1);
    std::vector<double> amp(kPeriod / 2 + 1, 0.0);
    tt_test::Rng rng(seed);
    for (std::uint32_t k = 1; k < kPeriod / 2; ++k) {
        const double f = k * kFs / kPeriod;
        const double phase = 2.0 * tt_test::kPi * rng.uniform();
        if (f < 20.0 || f > 20000.0) continue;
        amp[k] = std::sqrt(power(f));
        spec[k] = std::polar(amp[k], phase);
    }
    const auto half = static_cast<std::uint32_t>(std::lround(10.0 * kPeriod / kFs));
    for (const double f : tones) {
        const auto k = static_cast<std::uint32_t>(std::lround(f * kPeriod / kFs));
        double sum = 0.0;
        for (std::uint32_t j = k - half; j <= k + half; ++j) sum += amp[j] * amp[j];
        spec[k] = std::polar(std::sqrt(sum), 1.0);
    }
    std::vector<double> x(kPeriod);
    fft.inverse(spec.data(), x.data());
    return x;
}

double rms(const std::vector<double>& x) {
    double s = 0.0;
    for (const double v : x) s += v * v;
    return std::sqrt(s / static_cast<double>(x.size()));
}

// `seconds` of the loops, one per channel, all scaled by `scale`.
Chans looped(const std::vector<std::vector<double>>& loops, double scale, double seconds) {
    const auto n = static_cast<std::size_t>(seconds * kFs) / kBlock * kBlock;
    Chans x(loops.size(), std::vector<float>(n));
    for (std::size_t c = 0; c < loops.size(); ++c)
        for (std::size_t i = 0; i < n; ++i) x[c][i] = static_cast<float>(loops[c][i % kPeriod] * scale);
    return x;
}

Chans render(Processor& p, const Chans& x) {
    const auto ch = static_cast<std::uint32_t>(x.size());
    Chans y(ch, std::vector<float>(x[0].size()));
    const Transport tr;
    for (std::size_t pos = 0; pos + kBlock <= x[0].size(); pos += kBlock) {
        const float* in[2] = {&x[0][pos], &x[ch - 1][pos]};
        float* out[2] = {&y[0][pos], &y[ch - 1][pos]};
        const AudioBuffers io{in, out, nullptr, ch, 0, kBlock};
        p.process(io, nullptr, 0, tr);
    }
    return y;
}

// ltas() and normalise() of tools/timbre_match.py on the channels' mean over
// [start, start + len): dB per grid point, mean power over the grid = 0 dB.
std::vector<double> ltas_db(const Chans& x, std::size_t start, std::size_t len, const std::vector<double>& hz) {
    static sonora::dsp::RealFft fft;
    static bool ready = false;
    if (!ready) {
        fft.prepare(kWelch);
        ready = true;
    }
    std::vector<double> frame(kWelch), power(kWelch / 2 + 1, 0.0);
    std::vector<std::complex<double>> spec(kWelch / 2 + 1);
    for (std::size_t pos = start; pos + kWelch <= start + len && pos + kWelch <= x[0].size(); pos += kWelch / 2) {
        for (std::uint32_t i = 0; i < kWelch; ++i) {
            double m = 0.0;
            for (const auto& ch : x) m += ch[pos + i];
            const double w = 0.5 - 0.5 * std::cos(2.0 * tt_test::kPi * i / kWelch);
            frame[i] = w * m / static_cast<double>(x.size());
        }
        fft.forward(frame.data(), spec.data());
        for (std::uint32_t k = 0; k <= kWelch / 2; ++k) power[k] += std::norm(spec[k]);
    }
    const double bin_hz = kFs / kWelch;
    std::vector<double> db(hz.size());
    double mean = 0.0;
    for (std::size_t i = 0; i < hz.size(); ++i) {
        const double c = hz[i];
        const double w = 0.5 * std::max(c * (std::pow(2.0, 1.0 / 96.0) - std::pow(2.0, -1.0 / 96.0)), 20.0);
        const auto lo = static_cast<long>(std::ceil((c - w) / bin_hz));
        const auto hi = static_cast<long>(std::ceil((c + w) / bin_hz)) - 1;
        double sum = 0.0;
        for (long k = lo; k <= hi; ++k) sum += power[static_cast<std::size_t>(k)];
        const double p = sum / static_cast<double>(hi - lo + 1) + 1e-30;
        db[i] = 10.0 * std::log10(p);
        mean += p;
    }
    const double off = 10.0 * std::log10(mean / static_cast<double>(hz.size()));
    for (double& v : db) v -= off;
    return db;
}

std::vector<double> normalised(std::vector<double> db) {
    double mean = 0.0;
    for (const double v : db) mean += std::pow(10.0, v / 10.0);
    const double off = 10.0 * std::log10(mean / static_cast<double>(db.size()));
    for (double& v : db) v -= off;
    return db;
}

struct Error {
    double point_mean = 0.0;   // mean |target - measured| point by point (a diagnostic)
    double smooth_mean = 0.0;  // the bar: the same after 1/6 octave of smoothing
    double smooth_max = 0.0;
    std::vector<double> smooth;
};

// target and measured both normalised; 1/6 octave is 16 points of the grid.
Error error_of(const std::vector<double>& target, const std::vector<double>& measured) {
    const auto n = static_cast<long>(target.size());
    Error e;
    e.smooth.assign(target.size(), 0.0);
    for (long i = 0; i < n; ++i) {
        e.point_mean += std::fabs(target[static_cast<std::size_t>(i)] - measured[static_cast<std::size_t>(i)]);
        double acc = 0.0;
        long cnt = 0;
        for (long j = std::max(0L, i - 8); j <= std::min(n - 1, i + 8); ++j, ++cnt)
            acc += target[static_cast<std::size_t>(j)] - measured[static_cast<std::size_t>(j)];
        const double s = acc / static_cast<double>(cnt);
        e.smooth[static_cast<std::size_t>(i)] = s;
        e.smooth_mean += std::fabs(s);
        e.smooth_max = std::max(e.smooth_max, std::fabs(s));
    }
    e.point_mean /= static_cast<double>(n);
    e.smooth_mean /= static_cast<double>(n);
    return e;
}

std::string target_file(const fs::path& dir, const std::string& name, const std::vector<double>& hz, const Curve& db,
                        double weight) {
    std::string a = "[", b = "[", c = "[";
    for (std::size_t i = 0; i < hz.size(); ++i) {
        const char* sep = i ? "," : "";
        char t[64];
        std::snprintf(t, sizeof t, "%.9f", hz[i]);
        a += sep + std::string(t);
        std::snprintf(t, sizeof t, "%.6f", db(hz[i]));
        b += sep + std::string(t);
        std::snprintf(t, sizeof t, "%.4f", weight);
        c += sep + std::string(t);
    }
    const fs::path p = dir / name;
    std::ofstream(p, std::ios::binary) << "{\"bands_hz\":" + a + "],\"db\":" + b + "],\"weight\":" + c + "]}";
    return p.string();
}

// As the owner's session set it: mode Match, target File, and nothing else
// but what the case names. match_depth is left at its default, 100 %.
std::unique_ptr<Processor> make(const std::string& file, float average, float range, std::uint32_t channels) {
    auto p = make_tonaltrim();
    p->set_param(kMode, 1.0f);
    p->set_param(kTarget, 3.0f);
    p->set_param(kMatchAverage, average);
    if (range > 0.0f) p->set_param(kMatchRange, range);
    std::string err;
    if (!p->files()->load(0, file, err)) {
        std::fprintf(stderr, "load: %s\n", err.c_str());
        std::abort();
    }
    if (!p->prepare(kFs, kBlock, channels)) std::abort();
    return p;
}

std::size_t at(double seconds) { return static_cast<std::size_t>(seconds * kFs); }

// In every window of `window` seconds the output is no further from the
// target than the input it was made from (the output lags by the latency).
int never_worse(const char* what, const Chans& x, const Chans& y, std::uint32_t latency, double window,
                const std::vector<double>& hz, const std::vector<double>& target) {
    for (double t = 0.0; at(t + window) + latency <= x[0].size(); t += window) {
        const Error in = error_of(target, ltas_db(x, at(t), at(window), hz));
        const Error out = error_of(target, ltas_db(y, at(t) + latency, at(window), hz));
        std::printf("%s: %4.1f s  smoothed error in %.2f dB, out %.2f dB\n", what, t, in.smooth_mean, out.smooth_mean);
        CHECK_LE(out.smooth_mean, in.smooth_mean + kNeverWorseSlackDb, "smoothed error of the output in a window (dB)");
    }
    return 0;
}

// The track of T1: pink, two 7 dB notches a third of an octave wide, a +-3 dB
// ripple of two cycles per octave above 250 Hz, and five partials of 98 Hz.
double track_db(double f) {
    const double ripple = 3.0 * std::sin(2.0 * tt_test::kPi * 2.0 * std::log2(f / 250.0)) * std::clamp((f - 200.0) / 100.0, 0.0, 1.0);
    return -7.0 * gauss(f, 700.0, 0.14) - 7.0 * gauss(f, 2200.0, 0.14) + ripple;
}
double track_power(double f) { return std::pow(10.0, track_db(f) / 10.0) / f; }
// The target: pink, tilted 1.5 dB per octave, a 2 dB bump around 1.5 kHz, and
// 17 dB of level that must not matter.
double smooth_target_db(double f) {
    return -10.0 * std::log10(f) - 1.5 * std::log2(f / 700.0) + 2.0 * gauss(f, 1500.0, 0.5) + 17.0;
}

std::vector<double> on_grid(const std::vector<double>& hz, const Curve& db) {
    std::vector<double> t(hz.size());
    for (std::size_t i = 0; i < hz.size(); ++i) t[i] = db(hz[i]);
    return normalised(t);
}

constexpr double kRunSeconds = 19.0, kEvalFrom = 13.5, kEvalSeconds = 5.5;  // the hold lands near 12.3 s

struct T1Run {
    std::string state;  // saved after the hold
    std::string file;
    Chans x;
};

// T1, stereo and mono, plus the sign and the level convention.
int t1_reaches_target(const fs::path& dir, std::uint32_t channels, T1Run* keep) {
    const std::vector<double> hz = grid();
    CHECK(hz.size() == 598);
    const std::vector<double> tones = {98.0, 196.0, 294.0, 392.0, 490.0};
    std::vector<std::vector<double>> loops;
    for (std::uint32_t c = 0; c < channels; ++c) loops.push_back(multisine(track_power, 11 + c, tones));
    const Chans x = looped(loops, 0.1 / rms(loops[0]), kRunSeconds);
    const std::string file = target_file(dir, "t1.json", hz, smooth_target_db, 1.0);
    const std::vector<double> target = on_grid(hz, smooth_target_db);
    auto p = make(file, 12.0f, 0.0f, channels);
    const std::uint32_t lat = p->latency();
    const Chans y = render(*p, x);

    const std::vector<double> in_db = ltas_db(x, at(kEvalFrom), at(kEvalSeconds), hz);
    const std::vector<double> out_db = ltas_db(y, at(kEvalFrom) + lat, at(kEvalSeconds), hz);
    const Error before = error_of(target, in_db), after = error_of(target, out_db);
    std::printf("T1 %u ch: point error %.2f -> %.2f dB; smoothed mean %.2f -> %.2f dB, max %.2f -> %.2f dB\n", channels,
                before.point_mean, after.point_mean, before.smooth_mean, after.smooth_mean, before.smooth_max,
                after.smooth_max);
    CHECK(before.smooth_mean >= 2.0);  // the test is meaningful
    CHECK_LE(after.smooth_mean, kSmoothBarDb, "T1 smoothed mean error to the target (dB)");
    CHECK_LE(after.smooth_max, kSmoothMaxDb, "T1 smoothed max error to the target (dB)");
    // The sign, in the script's convention (both curves at mean power 0 dB,
    // gain = target - track): where the track sits under the target (the
    // 700 Hz notch) the filter boosts, by most of what is missing.
    const auto notch = static_cast<std::size_t>(std::lower_bound(hz.begin(), hz.end(), 700.0) - hz.begin());
    const double need = target[notch] - in_db[notch], got = out_db[notch] - in_db[notch];
    std::printf("T1 %u ch: at 700 Hz target - track %.2f dB, realised gain %+.2f dB\n", channels, need, got);
    CHECK(need > 2.5);
    CHECK(got > 0.6 * need);
    for (const auto& ch : y)
        for (const float v : ch) CHECK(std::isfinite(v));
    if (never_worse(channels == 2 ? "T1 2 ch" : "T1 1 ch", x, y, lat, 3.0, hz, target) != 0) return 1;
    if (keep != nullptr) {
        keep->state = save_state(*p);
        keep->file = file;
        keep->x = x;
    }
    return 0;
}

// R18: a 16 dB hole in the track is filled when match_range is 18.
int r18_fills_a_deep_hole(const fs::path& dir) {
    const std::vector<double> hz = grid();
    const Curve power = [](double f) { return std::pow(10.0, -1.6 * gauss(f, 1200.0, 0.12)) / f; };
    const Curve pink_db = [](double f) { return -10.0 * std::log10(f) - 9.0; };
    const std::vector<std::vector<double>> loops = {multisine(power, 21)};
    const Chans x = looped(loops, 0.1 / rms(loops[0]), kRunSeconds);
    const std::vector<double> target = on_grid(hz, pink_db);
    auto p = make(target_file(dir, "r18.json", hz, pink_db, 1.0), 12.0f, 18.0f, 1);
    const Chans y = render(*p, x);
    const std::vector<double> in_db = ltas_db(x, at(kEvalFrom), at(kEvalSeconds), hz);
    const Error before = error_of(target, in_db);
    const Error after = error_of(target, ltas_db(y, at(kEvalFrom) + p->latency(), at(kEvalSeconds), hz));
    const auto centre = static_cast<std::size_t>(std::lower_bound(hz.begin(), hz.end(), 1200.0) - hz.begin());
    double worst = 0.0;
    for (std::size_t i = 0; i < hz.size(); ++i)
        if (std::fabs(std::log2(hz[i] / 1200.0)) <= 0.4) worst = std::max(worst, std::fabs(after.smooth[i]));
    std::printf("R18: the hole asks for %.2f dB at 1.2 kHz; smoothed error around it after %.2f dB, mean %.2f dB\n",
                target[centre] - in_db[centre], worst, after.smooth_mean);
    CHECK(target[centre] - in_db[centre] >= 15.0);  // more than the old 12 dB ceiling
    CHECK(before.smooth_max >= 8.0);
    CHECK_LE(worst, 1.0, "R18 smoothed error around a 16 dB hole with match_range 18 (dB)");
    CHECK_LE(after.smooth_mean, kSmoothBarDb, "R18 smoothed mean error (dB)");
    return 0;
}

// T2: the track alternates a low-heavy and a mid-heavy second. With the
// owner's match_average of 1 s the old engine redesigned from the last second
// every two; now it is flat for 8 s and then holds one filter, and the saved
// measurement no longer moves.
int t2_not_a_moving_eq(const fs::path& dir, float average, double seconds) {
    const std::vector<double> hz = grid();
    const Curve pa = [](double f) { return std::pow(10.0, 0.6 * gauss(f, 120.0, 0.8)) / f; };
    const Curve pb = [](double f) { return std::pow(10.0, 0.6 * gauss(f, 1800.0, 0.7)) / f; };
    const std::vector<double> a = multisine(pa, 31), b = multisine(pb, 32);
    const double scale = 0.1 / rms(a);
    const auto n = at(seconds) / kBlock * kBlock;
    Chans x(1, std::vector<float>(n));
    for (std::size_t i = 0; i < n; ++i) {
        const bool second_b = (i / at(1.0)) % 2 == 1;
        x[0][i] = static_cast<float>((second_b ? b : a)[i % kPeriod] * scale);
    }
    // The target: the mean of the two, reshaped by a tilt and a bump.
    const Curve t_db = [&](double f) {
        return 10.0 * std::log10(0.5 * (pa(f) + pb(f))) - 1.5 * std::log2(f / 700.0) + 3.0 * gauss(f, 1000.0, 0.4);
    };
    const std::vector<double> target = on_grid(hz, t_db);
    auto p = make(target_file(dir, "t2.json", hz, t_db, 1.0), average, 0.0f, 1);
    const std::uint32_t lat = p->latency();
    // In two halves, to read the state at the half and at the end.
    const std::size_t cut = at(seconds - 4.0) / kBlock * kBlock;
    const Chans x1(1, std::vector<float>(x[0].begin(), x[0].begin() + static_cast<long>(cut)));
    const Chans x2(1, std::vector<float>(x[0].begin() + static_cast<long>(cut), x[0].end()));
    Chans y = render(*p, x1);
    const std::string held_then = save_state(*p);
    const Chans y2 = render(*p, x2);
    const std::string held_now = save_state(*p);
    y[0].insert(y[0].end(), y2[0].begin(), y2[0].end());
    // Settled, and in the state, then and now (it goes on learning, so the
    // two need not be the same text: test_match_profile.cpp bounds the drift).
    CHECK(held_then.find("\"data\"") != std::string::npos);
    CHECK(held_now.find("\"data\"") != std::string::npos);
    char what[48];
    std::snprintf(what, sizeof what, "T2 average %.0f s", static_cast<double>(average));
    // Windows of one low second and one mid second: the same spectrum in each.
    if (never_worse(what, x, y, lat, 2.0, hz, target) != 0) return 1;
    // The bar over 4 s, two of each: Welch's taper at the ends of a window
    // weighs one kind of second more than the other, less so over four.
    const double last = seconds - 4.0 - 0.5;
    const Error before = error_of(target, ltas_db(x, at(last), at(4.0), hz));
    const Error after = error_of(target, ltas_db(y, at(last) + lat, at(4.0), hz));
    std::printf("%s: smoothed mean error %.2f -> %.2f dB in the last window\n", what, before.smooth_mean, after.smooth_mean);
    CHECK(before.smooth_mean >= 1.5);
    CHECK_LE(after.smooth_mean, kSmoothBarDb, "T2 smoothed mean error once held (dB)");
    return 0;
}

// T3: the state saved after T1's hold. A new instance that loads it is
// converged from its first second, long before it could have learned anything
// (nothing is designed from under 8 s of signal); one without it is flat.
int t3_state_starts_converged(const T1Run& t1) {
    const std::vector<double> hz = grid();
    const std::vector<double> target = on_grid(hz, smooth_target_db);
    CHECK(t1.state.find("\"data\"") != std::string::npos);
    auto restored = make_tonaltrim();
    std::string err;
    CHECK(load_state(*restored, t1.state, err));
    CHECK(restored->prepare(kFs, kBlock, 2));
    CHECK(save_state(*restored) == t1.state);  // the measurement survives a load it never ran
    auto fresh = make(t1.file, 12.0f, 0.0f, 2);
    const Chans head = {std::vector<float>(t1.x[0].begin(), t1.x[0].begin() + static_cast<long>(at(7.0))),
                        std::vector<float>(t1.x[1].begin(), t1.x[1].begin() + static_cast<long>(at(7.0)))};
    const Chans yr = render(*restored, head), yf = render(*fresh, head);
    const std::uint32_t lat = restored->latency();
    const Error with = error_of(target, ltas_db(yr, at(0.5) + lat, at(6.0), hz));
    const Error without = error_of(target, ltas_db(yf, at(0.5) + lat, at(6.0), hz));
    std::printf("T3: smoothed mean error over 0.5 .. 6.5 s: restored %.2f dB, fresh %.2f dB\n", with.smooth_mean,
                without.smooth_mean);
    CHECK_LE(with.smooth_mean, kSmoothBarDb, "T3 smoothed mean error of a restored instance before 8 s (dB)");
    CHECK(without.smooth_mean >= 2.0);  // a fresh one has not started: the unprocessed error
    // A state without the measurement learns again: flat over the same stretch.
    std::string bare = t1.state;
    const std::size_t key = bare.find("\"data\"");
    const std::size_t open = bare.find('"', bare.find(':', key));
    const std::size_t close = bare.find('"', open + 1);
    bare.replace(open + 1, close - open - 1, "");
    auto cleared = make_tonaltrim();
    CHECK(load_state(*cleared, bare, err));
    CHECK(cleared->prepare(kFs, kBlock, 2));
    const Error none = error_of(target, ltas_db(render(*cleared, head), at(0.5) + lat, at(6.0), hz));
    CHECK(none.smooth_mean >= 2.0);
    // A measurement for another grid, or a mangled one, is refused whole.
    std::string wrong = t1.state;
    wrong.replace(wrong.find("match-learned 2 598"), 19, "match-learned 2 597");
    CHECK(!load_state(*cleared, wrong, err) && !err.empty());
    return 0;
}

// T4: the weights the first target file carried (0.35 on average) leave about
// two thirds of every difference in place, whatever the filter: such a file
// cannot meet the bar. tools/timbre_match.py now writes 1 where the
// references agree within 3 dB.
int t4_low_weights_cap_the_match(const fs::path& dir) {
    const std::vector<double> hz = grid();
    const std::vector<std::vector<double>> loops = {multisine(track_power, 11)};
    const Chans x = looped(loops, 0.1 / rms(loops[0]), kRunSeconds);
    const std::vector<double> target = on_grid(hz, smooth_target_db);
    auto p = make(target_file(dir, "t4.json", hz, smooth_target_db, 0.35), 12.0f, 0.0f, 1);
    const Chans y = render(*p, x);
    const Error before = error_of(target, ltas_db(x, at(kEvalFrom), at(kEvalSeconds), hz));
    const Error after = error_of(target, ltas_db(y, at(kEvalFrom) + p->latency(), at(kEvalSeconds), hz));
    const double left = after.point_mean / before.point_mean;
    std::printf("T4 weights 0.35: point error %.2f -> %.2f dB (%.0f %% left); smoothed mean %.2f -> %.2f dB\n",
                before.point_mean, after.point_mean, 100.0 * left, before.smooth_mean, after.smooth_mean);
    CHECK(left > 0.45 && left < 0.85);
    CHECK(after.smooth_mean > kSmoothBarDb);
    CHECK(after.smooth_mean < before.smooth_mean);
    return 0;
}

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / ("sonora_tonaltrim_match_converge_" + std::to_string(std::rand()) + "_" +
                                                       std::to_string(reinterpret_cast<std::uintptr_t>(&dir)));
    fs::create_directories(dir);
    T1Run t1;
    int r = t1_reaches_target(dir, 2, &t1);
    r = r != 0 ? r : t3_state_starts_converged(t1);
    r = r != 0 ? r : t1_reaches_target(dir, 1, nullptr);
    r = r != 0 ? r : r18_fills_a_deep_hole(dir);
    r = r != 0 ? r : t2_not_a_moving_eq(dir, 1.0f, 14.0);
    // SONORA_DSP_QUICK: the owner's failing setting above is the one that
    // must never regress; the long average is the nightly's.
    if (!dsp_quick()) r = r != 0 ? r : t2_not_a_moving_eq(dir, 12.0f, 18.0);
    r = r != 0 ? r : t4_low_weights_cap_the_match(dir);
    std::error_code ec;
    fs::remove_all(dir, ec);
    if (r == 0) std::printf("test_native_tonaltrim_match_converge: pass\n");
    return r;
}
