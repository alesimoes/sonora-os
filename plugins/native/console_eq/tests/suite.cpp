// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Console EQ against its bars (quality.json): every control is read here.
// Gains are a tone's level against the same unit flat, so the iron's corner
// divides out and what is left is the section under test.
// - selectors: the gain at each marked frequency (a shelf's is half its knob,
//   a bell's all of it; the high pass is 3 dB down at its corner with Q 1);
// - Q: a bell narrows and keeps its centre; a shelf gets a bump above 0.71;
//   the high pass's corner follows 20 log Q;
// - BELL, OFF, EQ IN, PHASE, OUTPUT, DRIVE; the zipper, latency, bypass,
//   non-finite, reset, denormal and golden checks are the harness's.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "sonora/dsp/math.h"
#include "sonora/measure/measure.h"
#include "sonora/native/console_eq.h"

namespace sonora::native::suites {

namespace {

using namespace console_eq;
using measure::Chans;
using measure::Config;
using measure::Suite;

std::string fmt(const char* f, double a, double b = 0.0) {
    char buf[200];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}

double db(double lin) { return 20.0 * std::log10(std::fmax(lin, 1e-30)); }

constexpr double kFs = 48000.0;

std::unique_ptr<Processor> measuring(const Suite& s, const Config& c, std::uint32_t channels = 1) {
    auto p = s.make();
    measure::apply(*p, c);
    p->prepare(kFs, 128, channels);
    return p;
}

// Amplitude of the component at f in y from `from`, Hann-windowed.
double tone_amp(const std::vector<float>& y, std::size_t from, double f) {
    const std::size_t n = y.size() - from;
    double re = 0.0, im = 0.0, wsum = 0.0;
    const double w0 = dsp::kTwoPi * f / kFs;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(n));
        const double ph = w0 * static_cast<double>(from + i);
        re += w * y[from + i] * std::cos(ph);
        im -= w * y[from + i] * std::sin(ph);
        wsum += w;
    }
    return 2.0 * std::hypot(re, im) / wsum;
}

double level_db(const Suite& s, double f, const Config& c, double dbfs = -40.0) {
    auto p = measuring(s, c);
    const double settle = std::fmax(0.4, 8.0 / f);
    const Chans y = measure::render(*p, measure::sine(kFs, f, dbfs, settle + 0.8, 1));
    return db(tone_amp(y[0], static_cast<std::size_t>(settle * kFs), f)) - dbfs;
}

// The gain of a setting at f, against the flat unit.
double gain_db(const Suite& s, double f, const Config& c) { return level_db(s, f, c) - level_db(s, f, {}); }

// ---- the selectors, at their marked frequencies -------------------------------

void marked(Suite& s) {
    const double bar = s.bar("response.at_mark_db");
    for (int i = 0; i < kHighSteps; ++i) {
        const double f = kHighFreqs[i];
        const Config shelf = {{"high_freq", float(i)}, {"high_gain", 12.0f}};
        s.check_le(fmt("high shelf +12 dB at %.0f Hz: distance from +6 dB at the mark", f),
                   std::fabs(gain_db(s, f, shelf) - 6.0), bar, "dB");
        const Config bell = {{"high_freq", float(i)}, {"high_gain", -12.0f}, {"high_bell", 1.0f}};
        s.check_le(fmt("high bell -12 dB at %.0f Hz: distance from -12 dB at the mark", f),
                   std::fabs(gain_db(s, f, bell) + 12.0), bar, "dB");
    }
    for (int i = 1; i < kMidSteps; ++i) {
        const double f = kMidFreqs[i];
        const Config c = {{"mid_freq", float(i)}, {"mid_gain", 12.0f}};
        s.check_le(fmt("mid +12 dB at %.0f Hz: distance from +12 dB at the mark", f),
                   std::fabs(gain_db(s, f, c) - 12.0), bar, "dB");
    }
    for (int i = 1; i < kLowSteps; ++i) {
        const double f = kLowFreqs[i];
        const Config shelf = {{"low_freq", float(i)}, {"low_gain", 12.0f}};
        s.check_le(fmt("low shelf +12 dB at %.0f Hz: distance from +6 dB at the mark", f),
                   std::fabs(gain_db(s, f, shelf) - 6.0), bar, "dB");
        const Config bell = {{"low_freq", float(i)}, {"low_gain", -12.0f}, {"low_bell", 1.0f}};
        s.check_le(fmt("low bell -12 dB at %.0f Hz: distance from -12 dB at the mark", f),
                   std::fabs(gain_db(s, f, bell) + 12.0), bar, "dB");
    }
    for (int i = 1; i < kHpfSteps; ++i) {
        const double f = kHpfFreqs[i];
        const Config c = {{"hpf_freq", float(i)}};
        s.check_le(fmt("high pass %.0f Hz, Q 1: distance from -3.01 dB at the corner", f),
                   std::fabs(gain_db(s, f, c) + 3.0103), bar, "dB");
        // 18 dB/oct: |H|^2 = 1 / (1 + (f0/f)^6), -36.1 dB two octaves down.
        s.check_le(fmt("high pass %.0f Hz: distance from -36.1 dB two octaves below", f),
                   std::fabs(gain_db(s, f / 4.0, c) + 36.13), s.bar("response.slope_db"), "dB");
    }
    // A selector at OFF takes its section out whatever its gain says.
    const Config off = {{"mid_gain", 12.0f}, {"low_gain", 12.0f}};
    double worst = 0.0;
    for (double f : {35.0, 60.0, 360.0, 1600.0, 7200.0}) worst = std::fmax(worst, std::fabs(gain_db(s, f, off)));
    s.check_le("mid and low frequency OFF, gains +12 dB: worst |gain|", worst, s.bar("flat_db"), "dB");
}

// ---- Q and BELL ------------------------------------------------------------------

void widths(Suite& s) {
    struct Bell {
        const char* name;
        Config base;
        const char* q;
        double f0;
    };
    const Bell bells[] = {
        {"mid 1.6 kHz", {{"mid_freq", 3.0f}, {"mid_gain", 12.0f}}, "mid_q", 1600.0},
        {"low bell 110 Hz", {{"low_freq", 3.0f}, {"low_gain", 12.0f}, {"low_bell", 1.0f}}, "low_q", 110.0},
        {"high bell 8 kHz", {{"high_freq", 0.0f}, {"high_gain", 12.0f}, {"high_bell", 1.0f}}, "high_q", 8000.0},
    };
    for (const Bell& b : bells) {
        double at[2], off[2];
        const float qs[2] = {0.5f, 2.5f};
        for (int i = 0; i < 2; ++i) {
            Config c = b.base;
            c.push_back({b.q, qs[i]});
            at[i] = gain_db(s, b.f0, c);
            off[i] = gain_db(s, b.f0 / 2.0, c);
        }
        s.check_le(std::string(b.name) + ": centre gain, Q 0.5 against Q 2.5", std::fabs(at[0] - at[1]),
                   s.bar("q.centre_db"), "dB");
        s.check(std::string(b.name) + ": an octave below the centre, Q 2.5 is lower than Q 0.5 by at least",
                off[0] - off[1], s.bar("q.narrower_db"), off[0] - off[1] >= s.bar("q.narrower_db"), "dB");
    }
    struct Shelf {
        const char* name;
        Config base;
        const char* q;
        std::vector<double> plateau_side;  // frequencies from the corner into the boosted side
    };
    const Shelf shelves[] = {
        {"low shelf 110 Hz", {{"low_freq", 3.0f}, {"low_gain", 12.0f}}, "low_q", {30.0, 45.0, 60.0, 75.0, 90.0}},
        {"high shelf 8 kHz", {{"high_freq", 0.0f}, {"high_gain", 12.0f}}, "high_q",
         {10000.0, 12000.0, 14000.0, 16000.0, 19000.0}},
    };
    for (const Shelf& sh : shelves) {
        double over[2];
        const float qs[2] = {0.71f, 2.5f};
        for (int i = 0; i < 2; ++i) {
            Config c = sh.base;
            c.push_back({sh.q, qs[i]});
            over[i] = -100.0;
            for (double f : sh.plateau_side) over[i] = std::fmax(over[i], gain_db(s, f, c) - 12.0);
        }
        s.check_le(std::string(sh.name) + " +12 dB, Q 0.71: overshoot", over[0], s.bar("q.shelf_plain_db"), "dB");
        s.check(std::string(sh.name) + " +12 dB, Q 2.5: a bump of at least", over[1], s.bar("q.shelf_bump_db"),
                over[1] >= s.bar("q.shelf_bump_db"), "dB");
    }
    // BELL: far past the corner a bell is back near flat, a shelf is not.
    const double low_bell = gain_db(s, 30.0, {{"low_freq", 4.0f}, {"low_gain", 12.0f}, {"low_bell", 1.0f}});
    const double low_shelf = gain_db(s, 30.0, {{"low_freq", 4.0f}, {"low_gain", 12.0f}});
    s.check_le("low 220 Hz BELL: gain at 30 Hz", low_bell, s.bar("bell.returns_db"), "dB",
               fmt("shelf %.2f dB", low_shelf));
    s.check("low 220 Hz shelf: gain at 30 Hz above the bell's by at least 6 dB", low_shelf - low_bell, 6.0,
            low_shelf - low_bell >= 6.0, "dB");
    // The high pass's Q is the height at its corner: 20 log Q - 3.01 dB.
    for (float q : {0.5f, 2.5f}) {
        const double g = gain_db(s, 80.0, {{"hpf_freq", 2.0f}, {"hpf_q", q}});
        s.check_le(fmt("high pass 80 Hz, Q %.1f: distance from the corner gain", q),
                   std::fabs(g - (db(q) - 3.0103)), s.bar("response.at_mark_db"), "dB");
    }
}

// ---- switches, levels and the iron ------------------------------------------------

double max_diff(const Chans& a, const Chans& b, double sign) {
    double d = 0.0;
    for (std::size_t c = 0; c < a.size(); ++c)
        for (std::size_t i = 0; i < a[c].size(); ++i)
            d = std::fmax(d, std::fabs(static_cast<double>(a[c][i]) - sign * b[c][i]));
    return d;
}

void switches(Suite& s) {
    const Chans x = measure::noise(kFs, -12.0, 0.5, 11u);
    const Config busy = {{"hpf_freq", 2.0f}, {"low_freq", 2.0f}, {"low_gain", 9.0f},
                         {"mid_freq", 3.0f}, {"mid_gain", -9.0f}, {"high_gain", 9.0f}};
    auto run = [&](Config c) {
        auto p = measuring(s, c, 2);
        return measure::render(*p, x);
    };
    {
        Config out = busy;
        out.push_back({"eq_in", 0.0f});
        s.check_le("EQ IN off against the flat unit: max |difference|", db(max_diff(run(out), run({}), 1.0)),
                   s.bar("null_db"), "dB");
    }
    {
        Config inv = busy;
        inv.push_back({"phase", 1.0f});
        s.check_le("PHASE: inverted output plus the plain one: max |sum|", db(max_diff(run(inv), run(busy), -1.0)),
                   s.bar("null_db"), "dB");
    }
    s.check_le("output +6 dB: gain error", std::fabs(gain_db(s, 1000.0, {{"output", 6.0f}}) - 6.0), s.bar("flat_db"),
               "dB");
    for (float drive : {-20.0f, 10.0f})
        s.check_le(fmt("drive %.0f dB: small-signal gain at 1 kHz", drive),
                   std::fabs(gain_db(s, 1000.0, {{"drive", drive}})), s.bar("iron.small_signal_db"), "dB");
    auto thd = [&](double f, float drive, double dbfs) {
        auto p = measuring(s, {{"drive", drive}});
        const Chans y = measure::render(*p, measure::sine(kFs, f, dbfs, 2.0, 1));
        return measure::thdn_db(y[0], static_cast<std::size_t>(kFs), kFs, f);
    };
    s.check_le("1 kHz at -18 dBFS, drive 0: THD+N", thd(1000.0, 0.0f, -18.0), s.bar("linear_thdn_db"), "dB");
    const double rise = thd(40.0, 10.0f, -6.0) - thd(40.0, -20.0f, -6.0);
    s.check("40 Hz at -6 dBFS: THD+N from drive -20 to +10 rises by at least", rise, s.bar("iron.drive_rise_db"),
            rise >= s.bar("iron.drive_rise_db"), "dB");
    const double lf = thd(40.0, 10.0f, -6.0) - thd(1000.0, 10.0f, -6.0);
    s.check("drive +10, -6 dBFS: THD+N at 40 Hz above 1 kHz by at least", lf, s.bar("iron.lf_first_db"),
            lf >= s.bar("iron.lf_first_db"), "dB");
}

// Selectors and BELL are not automatable knobs, but they are turned while audio
// runs: a 100 Hz tone must not click through any of their changes.
void selector_clicks(Suite& s) {
    auto p = measuring(s, {{"low_freq", 2.0f}, {"low_gain", 9.0f}, {"mid_gain", 9.0f}, {"high_gain", 9.0f}});
    const Chans in = measure::zipper_tone(kFs, 3.0, -12.0);
    std::vector<measure::Event> ev;
    std::uint64_t at = 24000;
    auto turn = [&](const char* id, float v) {
        ev.push_back({at, measure::param_index(*p, id), v});
        at += 9600;
    };
    turn("low_freq", 4.0f);
    turn("low_freq", 0.0f);
    turn("low_freq", 1.0f);
    turn("mid_freq", 2.0f);
    turn("mid_freq", 0.0f);
    turn("hpf_freq", 2.0f);
    turn("hpf_freq", 4.0f);
    turn("hpf_freq", 0.0f);
    turn("high_freq", 0.0f);
    turn("low_bell", 1.0f);
    turn("high_bell", 1.0f);
    turn("phase", 1.0f);
    const Chans y = measure::render(*p, in, ev);
    s.check_le("every selector and switch turned under a 100 Hz tone: peak above 5 kHz",
               db(measure::hf_residue_peak(y[0], kFs, 4800)), s.bar("switch_hf_dbfs"), "dBFS");
}

void hot(Suite& s) {
    auto p = measuring(s,
                       {{"drive", 10.0f}, {"output", 18.0f}, {"low_freq", 2.0f}, {"low_gain", 16.0f},
                        {"mid_freq", 3.0f}, {"mid_gain", 18.0f}, {"high_gain", 16.0f}},
                       2);
    const Chans y = measure::render(*p, measure::noise(kFs, 12.0, 0.5, 3u));
    double worst = 0.0;
    bool finite = true;
    for (const auto& ch : y)
        for (float v : ch) {
            finite = finite && std::isfinite(v);
            worst = std::fmax(worst, std::fabs(v));
        }
    s.check("+12 dBFS noise, everything boosted: output finite and bounded", worst, s.bar("hot.max_abs"),
            finite && worst <= s.bar("hot.max_abs"), "FS");
}

}  // namespace

measure::Config console_eq_golden_config() {
    return {{"drive", 3.0f},    {"hpf_freq", 2.0f}, {"low_freq", 2.0f},  {"low_gain", 5.0f},
            {"mid_freq", 4.0f}, {"mid_gain", 4.0f}, {"high_gain", 3.5f}, {"output", -2.0f}};
}

int console_eq(const measure::Args& args) {
    Suite s("console_eq", [] { return make_console_eq(); }, args);
    marked(s);
    widths(s);
    switches(s);
    selector_clicks(s);
    hot(s);
    const Config golden = console_eq_golden_config();
    measure::check_common(s, golden, {{"default", {}}, {"busy", golden}});
    return s.finish();
}

}  // namespace sonora::native::suites
