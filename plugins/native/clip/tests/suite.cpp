// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Clip against its bars (quality.json).
// - Crest: a synthesised drum+bass fixture loses at least crest.min_drop_db
//   of crest factor at Input +6 dB, Ceiling -1 dBFS (Standard).
// - Transparency: a -20 dBFS tone below the knee comes out unchanged.
// - Ceiling: no output sample above the ceiling, at every quality, softness
//   and rate, on hot squares and on the fixture.
// - Aliasing of a hot 5 kHz tone, per quality; Off is reported, not barred
//   (ADR-0011 amendment 3).
// - The gain-reduction meter against the curve, re-derived here from the
//   plan's definition (the suite does not include the processor's source).
// - Latency (0 in Off), and the common checks.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "sonora/dsp/math.h"
#include "sonora/measure/measure.h"
#include "sonora/native/clip.h"
#include "sonora/native/processor_base.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

const char* const kQualityIds[] = {"eco", "standard", "high", "off"};
const double kPi = 3.14159265358979323846;

std::string hz(double fs) { return std::to_string(static_cast<int>(fs)) + " Hz"; }

std::string fmt(const char* f, double a, double b = 0.0) {
    char buf[200];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}

std::unique_ptr<Processor> made(const Suite& s, double fs, const Config& c, std::uint32_t channels = 2) {
    auto p = s.make();
    measure::apply(*p, c);
    p->prepare(fs, 128, channels);
    return p;
}

Chans aligned(Processor& p, const Chans& x) {
    const std::uint32_t lat = p.latency();
    Chans xp = x;
    for (auto& c : xp) c.resize(c.size() + lat, 0.0f);
    Chans y = measure::render(p, xp);
    for (auto& c : y) c.erase(c.begin(), c.begin() + lat);
    return y;
}

Config with_quality(Config c, int q) {
    c.push_back({"quality", static_cast<float>(q)});
    return c;
}

// ---- the stated curve, written out again from the plan ------------------------------

double ref_curve(double ceiling_db, double softness_pct, double x) {
    const double c = std::pow(10.0, ceiling_db / 20.0);
    const double k = c * std::pow(10.0, -6.0 * softness_pct / 100.0 / 20.0);
    const double xe = 2.0 * c - k;
    const double a = std::fabs(x);
    double v = c;
    if (a <= k) {
        v = a;
    } else if (a < xe) {
        const double t = a - k, w = xe - k;
        v = k + t - t * t / (2.0 * w);
    }
    return std::copysign(v, x);
}

// ---- the fixture -----------------------------------------------------------------

// Kick on every beat, snare on the off-beats, a saw bass under both; mono in
// stereo, normalised to a 0 dBFS sample peak. Deterministic (xorshift32).
Chans drum_bass(double fs, double seconds) {
    const std::size_t n = static_cast<std::size_t>(fs * seconds);
    std::vector<float> x(n);
    std::uint32_t r = 0x1234567u;
    double peak = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / fs;
        const double beat = std::fmod(t, 0.5);
        const bool off_beat = (static_cast<long>(t / 0.5) & 1) != 0;
        r ^= r << 13;
        r ^= r >> 17;
        r ^= r << 5;
        const double noise = static_cast<double>(r) / 2147483648.0 - 1.0;
        double v = 0.95 * std::exp(-beat / 0.05) * std::sin(2.0 * kPi * 55.0 * beat);
        if (off_beat) v += 0.6 * noise * std::exp(-beat / 0.04) + 0.3 * std::sin(2.0 * kPi * 190.0 * beat) * std::exp(-beat / 0.08);
        v += 0.12 * (2.0 * std::fmod(55.0 * t, 1.0) - 1.0);
        x[i] = static_cast<float>(v);
        peak = std::fmax(peak, std::fabs(v));
    }
    for (float& s : x) s = static_cast<float>(s / peak);
    return {x, x};
}

double crest_db(const std::vector<float>& x, std::size_t from = 0) {
    return measure::to_db(measure::peak(x, from) / measure::rms(x, from));
}

// ---- checks ----------------------------------------------------------------------

void crest(Suite& s) {
    const double fs = 48000.0;
    const Chans in = drum_bass(fs, measure::quick() ? 5.0 : 10.0);
    const double cin = crest_db(in[0]);
    s.check("fixture crest factor is a drum+bass one (12 dB or more)", cin, 12.0, cin >= 12.0, "dB");
    for (int q : {1, 3}) {
        auto p = made(s, fs, with_quality({{"input", 6.0f}, {"ceiling", -1.0f}, {"softness", 40.0f}}, q));
        const Chans y = aligned(*p, in);
        const double cout = crest_db(y[0], 4800);
        const double drop = cin - cout;
        const double rms_up = measure::to_db(measure::rms(y[0], 4800) / measure::rms(in[0], 4800));
        const std::string what = std::string("crest factor drop, input +6 dB, ceiling -1 dBFS, ") + kQualityIds[q];
        if (q == 1) {
            s.check(what, drop, s.bar("crest.min_drop_db"), drop >= s.bar("crest.min_drop_db"), "dB",
                    fmt("fixture %.1f dB -> %.1f dB", cin, cout));
        } else {
            s.info(what, drop, "dB", fmt("fixture %.1f dB -> %.1f dB", cin, cout));
        }
        s.info(std::string("RMS change through the clipper, ") + kQualityIds[q], rms_up, "dB");
    }
}

void transparency(Suite& s) {
    for (double fs : measure::kRates) {
        const Chans in = measure::sine(fs, 1000.0, -20.0, 0.5);
        for (int q = 0; q < 4; ++q) {
            if (measure::quick() && fs != 48000.0 && q != 3) continue;
            auto p = made(s, fs, with_quality({{"ceiling", -1.0f}, {"softness", 40.0f}}, q));
            const Chans y = aligned(*p, in);
            double worst = 0.0;
            // The oversampler's start-up settles within a few ms.
            for (std::size_t i = static_cast<std::size_t>(0.05 * fs); i < in[0].size(); ++i)
                worst = std::fmax(worst, std::fabs(static_cast<double>(y[0][i]) - in[0][i]));
            const double bar = s.bar(q == 3 ? "transparency.off_abs" : "transparency.os_abs");
            s.check(std::string("transparency, -20 dBFS tone below the knee, ") + kQualityIds[q] + ", " + hz(fs),
                    worst, bar, worst <= bar, "abs");
        }
    }
}

Chans square(double fs, double db, double seconds) {
    Chans x = measure::sine(fs, 997.0, 0.0, seconds);
    const float a = static_cast<float>(std::pow(10.0, db / 20.0));
    for (auto& c : x)
        for (float& v : c) v = v >= 0.0f ? a : -a;
    return x;
}

void ceiling(Suite& s) {
    const double ceil_db = -3.0;
    const double lin = std::pow(10.0, ceil_db / 20.0);
    const double limit = lin * (1.0 + s.bar("ceiling.rel_tol"));
    for (double fs : measure::kRates) {
        if (measure::quick() && fs != 48000.0) continue;
        const Chans fix = drum_bass(fs, 2.0);
        for (int q = 0; q < 4; ++q) {
            for (double soft : {0.0, 100.0}) {
                double worst = 0.0;
                bool finite = true;
                const Config cfg = with_quality({{"input", 12.0f}, {"ceiling", static_cast<float>(ceil_db)},
                                                 {"softness", static_cast<float>(soft)}, {"output", 6.0f}}, q);
                for (const Chans* in : {&fix}) {
                    auto p = made(s, fs, cfg);
                    for (const auto& c : measure::render(*p, *in))
                        for (float v : c) {
                            finite &= std::isfinite(v);
                            worst = std::fmax(worst, std::fabs(v));
                        }
                }
                for (double db : {12.0, 24.0}) {
                    auto p = made(s, fs, cfg);
                    for (const auto& c : measure::render(*p, square(fs, db, 0.3)))
                        for (float v : c) {
                            finite &= std::isfinite(v);
                            worst = std::fmax(worst, std::fabs(v));
                        }
                }
                s.check(std::string("ceiling -3 dBFS held, ") + kQualityIds[q] + fmt(", softness %.0f %%, ", soft) +
                            hz(fs) + ", fixture and squares +12/+24 dBFS",
                        worst, limit, finite && worst <= limit, "FS");
            }
        }
    }
}

void aliasing(Suite& s) {
    const double fs = 48000.0;
    const Chans in = measure::sine(fs, 5000.0, -6.0, 1.5);
    const char* bars[] = {"aliasing.eco_dbc", "aliasing.standard_dbc", "aliasing.high_dbc"};
    for (int q = 0; q < 4; ++q) {
        auto p = made(s, fs, with_quality({{"input", 12.0f}, {"ceiling", -1.0f}, {"softness", 40.0f}}, q));
        const Chans y = measure::render(*p, in);
        const std::size_t from = static_cast<std::size_t>(0.6 * fs);
        const double a = measure::alias_dbc(y[0], from, fs, 5000.0);
        const std::string what = std::string("aliasing, 5 kHz -6 dBFS, input +12 dB, ") + kQualityIds[q];
        if (q < 3) {
            const double bar = s.bar(bars[q]);
            s.check(what, a, bar, a <= bar, "dBc");
        } else {
            s.info(what + " (reported, not barred)", a, "dBc");
        }
    }
}

// The deepest reduction (dB, positive) the curve gives the actual input
// samples, which a +6 dB-over sine puts on the flat part.
void gr_meter(Suite& s) {
    const double fs = 48000.0;
    const double ceil_db = -1.0, soft = 40.0;
    // 1 kHz at 48 kHz: 48 samples a period, a sample lands on the peak.
    const Chans in = measure::sine(fs, 1000.0, ceil_db + 6.0, 0.5);
    for (int q : {1, 3}) {
        auto p = made(s, fs, with_quality({{"ceiling", static_cast<float>(ceil_db)}, {"softness", static_cast<float>(soft)}}, q));
        measure::render(*p, in);
        auto* base = dynamic_cast<ProcessorBase*>(p.get());
        plugin::TelemetrySnapshot snap;
        const bool ok = base != nullptr && base->telemetry().read(snap);
        double want = 0.0;
        for (std::size_t i = 4800; i < in[0].size(); ++i) {
            const double x = std::fabs(static_cast<double>(in[0][i]));
            if (x > 1e-9) want = std::fmax(want, -20.0 * std::log10(ref_curve(ceil_db, soft, x) / x));
        }
        const double got = ok ? snap.meters[clip::kMeterGr] : -1.0;
        const double tol = s.bar("gr.tolerance_db");
        s.check(std::string("gain-reduction meter vs the analytic curve, +6 dB over, ") + kQualityIds[q],
                std::fabs(got - want), tol, ok && std::fabs(got - want) <= tol, "dB",
                fmt("meter %.2f dB, curve %.2f dB", got, want));
    }
}

void off_latency(Suite& s) {
    for (double fs : measure::kRates)
        for (std::uint32_t ch : {1u, 2u}) {
            auto p = made(s, fs, {}, ch);
            s.check("a new instance reports latency 0 (Off), " + hz(fs) + ", " + std::to_string(ch) + " ch",
                    static_cast<double>(p->latency()), 0.0, p->latency() == 0, "samples");
        }
}

void cpu_qualities(Suite& s, const Config& golden) {
    if (!s.args().cpu) return;
    const Chans programme = measure::cpu_programme(48000.0, s.args().cpu_seconds, 12.0);
    const json::Value* held = s.quality("cpu.held");
    for (int q = 0; q < 4; ++q) {
        bool assert_bar = false;
        if (held != nullptr && held->is_array())
            for (const json::Value& h : held->items()) assert_bar |= h.text() == kQualityIds[q];
        measure::check_cpu_on(s, with_quality(golden, q), programme, std::string(", ") + kQualityIds[q], assert_bar);
    }
}

// Match takes the input gain back out, so a signal under the knee comes out at
// its own level; Delta and the clipped output add up to the gained input,
// delayed by the latency.
void listen_switches(Suite& s) {
    const double fs = 48000.0;
    {
        const Chans x = measure::sine(fs, 1000.0, -30.0, 0.5);
        auto p = made(s, fs, {{"input", 12.0f}, {"match", 1.0f}});
        const Chans y = measure::render(*p, x);
        double err = 0.0;
        for (std::size_t i = 0; i < x[0].size(); ++i) err = std::fmax(err, std::fabs(y[0][i] - x[0][i]));
        s.check_le("match: input +12 dB under the knee comes out as it went in", err, 1e-6, "FS");
    }
    for (int q : {3, 1}) {
        const Chans x = measure::sine(fs, 1000.0, -6.0, 0.5);
        const Config base = with_quality({{"input", 12.0f}, {"ceiling", -1.0f}}, q);
        Config d = base;
        d.push_back({"delta", 1.0f});
        auto wet = made(s, fs, base);
        auto removed = made(s, fs, d);
        const Chans a = measure::render(*wet, x), b = measure::render(*removed, x);
        const std::size_t lat = wet->latency();
        const double g = std::pow(10.0, 12.0 / 20.0);
        double err = 0.0;
        for (std::size_t i = lat; i < x[0].size(); ++i)
            err = std::fmax(err, std::fabs(a[0][i] + b[0][i] - g * x[0][i - lat]));
        s.check_le(std::string("delta: output + delta = gained input delayed, ") + kQualityIds[q], err, 1e-5, "FS");
    }
}

}  // namespace

measure::Config clip_golden_config() {
    return {{"input", 9.0f}, {"ceiling", -3.0f}, {"softness", 60.0f}, {"output", -1.0f}, {"quality", 1.0f}};
}

int clip(const measure::Args& args) {
    Suite s("clip", [] { return make_clip(); }, args);
    crest(s);
    transparency(s);
    ceiling(s);
    aliasing(s);
    gr_meter(s);
    off_latency(s);
    listen_switches(s);
    const Config golden = clip_golden_config();
    std::vector<std::pair<std::string, Config>> latency;
    for (int q = 0; q < 4; ++q) {
        if (measure::quick() && (q == 1 || q == 2)) continue;
        latency.push_back({kQualityIds[q], with_quality({}, q)});
    }
    measure::check_latency(s, latency);
    measure::check_nonfinite(s, golden);
    measure::check_reset(s, golden);
    measure::check_denormals(s, golden);
    // Clipping is on for part of every sweep: input 0..18 dB over a -20 dBFS
    // tone against a -6 dBFS ceiling.
    measure::check_zipper(s, {{"input", 6.0f}, {"ceiling", -6.0f}, {"softness", 40.0f}});
    measure::check_golden(s, golden);
    cpu_qualities(s, golden);
    return s.finish();
}

}  // namespace sonora::native::suites
