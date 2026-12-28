// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Air against its bars (quality.json).
// - Response: the processor's gain at a tone, against the product of its
//   sections' analog prototypes (common/dsp analog_response), including the
//   air shelf with its corner above Nyquist.
// - The Q laws: flat is unity, classic ignores the Q knobs, manual narrows.
// - Every corner and rate with the knobs at their stops stays finite.
// - The common checks (latency, non-finite, reset, denormals, zipper, golden
//   files, CPU).
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/measure/measure.h"
#include "sonora/native/air.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

std::string fmt(const char* f, double a, double b = 0.0) {
    char buf[240];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}

double db(double lin) { return 20.0 * std::log10(std::fmax(lin, 1e-30)); }

std::unique_ptr<Processor> measuring(const Suite& s, double fs, std::uint32_t channels, const Config& c) {
    auto p = s.make();
    measure::apply(*p, c);
    p->prepare(fs, 128, channels);
    return p;
}

double run_gain_db(const Suite& s, double fs, double f, const Config& c) {
    constexpr double dbfs = -40.0;
    auto p = measuring(s, fs, 1, c);
    const double settle = std::fmax(0.5, 8.0 / f);
    const Chans y = measure::render(*p, measure::sine(fs, f, dbfs, settle + 1.0, 1));
    const std::size_t from = static_cast<std::size_t>(settle * fs), n = y[0].size() - from;
    double re = 0.0, im = 0.0, wsum = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(n));
        const double ph = dsp::kTwoPi * f / fs * static_cast<double>(from + i);
        re += w * y[0][from + i] * std::cos(ph);
        im -= w * y[0][from + i] * std::sin(ph);
        wsum += w;
    }
    return db(2.0 * std::hypot(re, im) / wsum) - dbfs;
}

// Gains of the four bells, the 2.5 kHz shelf and the air shelf, the air
// corner's step, and the manual Qs (0: that end stays classic).
struct Setting {
    const char* name;
    double gain[air::kBands];
    int air_i;
    double low_q, high_q;
};

const Setting kSettings[] = {
    {"10 Hz +10 dB", {10, 0, 0, 0, 0, 0}, 2, 0, 0},
    {"40 Hz +15, 160 Hz -4.5", {0, 15, -4.5, 0, 0, 0}, 2, 0, 0},
    {"650 Hz +9, manual Q 2", {0, 0, 0, 9, 0, 0}, 2, 2.0, 0},
    {"2.5 kHz shelf +15", {0, 0, 0, 0, 15, 0}, 2, 0, 0},
    {"2.5 kHz shelf -4.5, manual Q 1", {0, 0, 0, 0, -4.5, 0}, 2, 0, 1.0},
    {"air 2.5 kHz +12", {0, 0, 0, 0, 0, 12}, 0, 0, 0},
    {"air 10 kHz +15", {0, 0, 0, 0, 0, 15}, 2, 0, 0},
    {"air 20 kHz +15", {0, 0, 0, 0, 0, 15}, 4, 0, 0},
    {"air 40 kHz +15", {0, 0, 0, 0, 0, 15}, 5, 0, 0},
    {"air 40 kHz +3, manual Q 1.4", {0, 0, 0, 0, 0, 3}, 5, 0, 1.4},
};

Config config_of(const Setting& st) {
    Config c = {{"g10", static_cast<float>(st.gain[0])},
                {"g40", static_cast<float>(st.gain[1])},
                {"g160", static_cast<float>(st.gain[2])},
                {"g650", static_cast<float>(st.gain[3])},
                {"g2k5", static_cast<float>(st.gain[4])},
                {"g_air", static_cast<float>(st.gain[5])},
                {"air_freq", static_cast<float>(st.air_i)}};
    if (st.low_q > 0) {
        c.push_back({"low_q_law", 1.0f});
        c.push_back({"low_q", static_cast<float>(st.low_q)});
    }
    if (st.high_q > 0) {
        c.push_back({"high_q_law", 1.0f});
        c.push_back({"high_q", static_cast<float>(st.high_q)});
    }
    return c;
}

double target_db(const Setting& st, double f) {
    using namespace air;
    std::complex<double> h = 1.0;
    for (int b = 0; b < kBands; ++b) {
        const bool low = b < kBells;
        const double manual = low ? st.low_q : st.high_q;
        const double hz = b == kBands - 1 ? kAirFreqs[st.air_i] : kBandHz[b];
        const dsp::Shape shape = low ? dsp::Shape::Peak : dsp::Shape::HighShelf;
        h *= dsp::analog_response({shape, hz, manual > 0 ? manual : kClassicQ[b], st.gain[b]}, f);
    }
    return db(std::abs(h));
}

void response(Suite& s) {
    const std::vector<double> rates = measure::quick() ? std::vector<double>{48000.0}
                                                       : std::vector<double>{44100.0, 48000.0, 96000.0};
    const double freqs[] = {20.0, 40.0, 100.0, 160.0, 650.0, 2500.0, 6000.0, 10000.0, 16000.0, 19000.0};
    for (const auto& st : kSettings) {
        for (double fs : rates) {
            double worst = 0.0, worst_f = 0.0;
            for (double f : freqs) {
                const double err = std::fabs(run_gain_db(s, fs, f, config_of(st)) - target_db(st, f));
                if (err > worst) {
                    worst = err;
                    worst_f = f;
                }
            }
            s.check_le(std::string(st.name) + fmt(", %.0f Hz: worst distance from the analog design", fs), worst,
                       s.bar("response.magnitude_db"), "dB", fmt("at %.0f Hz", worst_f));
        }
    }
}

void laws(Suite& s) {
    const double fs = 48000.0;
    double worst = 0.0;
    for (double f : {20.0, 160.0, 1000.0, 10000.0, 19000.0})
        worst = std::fmax(worst, std::fabs(run_gain_db(s, fs, f, {})));
    s.check_le("all knobs at zero: worst |gain|, 20 Hz to 19 kHz", worst, s.bar("flat_db"), "dB");
    const Config classic = {{"g160", 12.0f}};
    const Config turned = {{"g160", 12.0f}, {"low_q", 3.0f}};
    const Config manual = {{"g160", 12.0f}, {"low_q", 3.0f}, {"low_q_law", 1.0f}};
    const double at = run_gain_db(s, fs, 320.0, classic);
    s.check_le("classic law: the Q knob changes nothing an octave above 160 Hz",
               std::fabs(run_gain_db(s, fs, 320.0, turned) - at), s.bar("flat_db"), "dB");
    const double narrower = at - run_gain_db(s, fs, 320.0, manual);
    s.check("manual Q 3 against classic, 160 Hz +12 dB, an octave above: lower by at least", narrower,
            s.bar("manual_q_db"), narrower >= s.bar("manual_q_db"), "dB");
}

// Each control against the number on it: a bell reads its dB at its own
// frequency, a shelf half its dB at its corner (cookbook midpoint), Output
// is flat gain, and both Q knobs follow the analog design at their stops.
void controls(Suite& s) {
    const double fs = 48000.0, bar = s.bar("control_db"), loose = s.bar("response.magnitude_db");
    const char* const bells[] = {"g10", "g40", "g160", "g650"};
    for (int b = 0; b < air::kBells; ++b) {
        for (float g : {-4.5f, 15.0f}) {
            const double got = run_gain_db(s, fs, air::kBandHz[b], {{bells[b], g}});
            s.check_le(std::string(bells[b]) + fmt(" %.1f dB at its frequency", g), std::fabs(got - g), bar, "dB");
        }
    }
    for (float g : {-4.5f, 15.0f}) {
        const double got = run_gain_db(s, fs, air::kBandHz[air::kBells], {{"g2k5", g}});
        s.check_le(fmt("2.5 kHz shelf %.1f dB: half at the corner", g), std::fabs(got - 0.5 * g), loose, "dB");
    }
    // Up to 20 kHz; 40 kHz has no corner a session can measure.
    for (int i = 0; i < air::kAirFreqCount - 1; ++i) {
        const double got =
            run_gain_db(s, 96000.0, air::kAirFreqs[i], {{"g_air", 12.0f}, {"air_freq", static_cast<float>(i)}});
        s.check_le(fmt("air 12 dB at %.0f Hz: half at the corner", air::kAirFreqs[i]), std::fabs(got - 6.0), loose,
                   "dB");
    }
    const double top = run_gain_db(s, 96000.0, 20000.0, {{"g_air", 12.0f}, {"air_freq", 5.0f}});
    const double top_want = db(std::abs(dsp::analog_response(
        {dsp::Shape::HighShelf, 40000.0, air::kClassicQ[air::kBands - 1], 12.0}, 20000.0)));
    s.check_le("air 40 kHz at 20 kHz", std::fabs(top - top_want), loose, "dB");
    for (float out : {-12.0f, 12.0f}) {
        const double got = run_gain_db(s, fs, 1000.0, {{"output", out}});
        s.check_le(fmt("output %.0f dB", out), std::fabs(got - out), bar, "dB");
    }
    for (double q : {0.3, 3.0}) {
        const Setting st = {"low Q", {0, 0, 12, 0, 0, 0}, 2, q, 0};
        const double got = run_gain_db(s, fs, 320.0, config_of(st));
        s.check_le(fmt("low Q %.1f, an octave above 160 Hz", q), std::fabs(got - target_db(st, 320.0)), loose, "dB");
    }
    for (double q : {0.3, 1.4}) {
        const Setting st = {"high Q", {0, 0, 0, 0, 12, 0}, 2, 0, q};
        const double got = run_gain_db(s, fs, 5000.0, config_of(st));
        s.check_le(fmt("high Q %.1f, an octave above 2.5 kHz", q), std::fabs(got - target_db(st, 5000.0)), loose, "dB");
    }
}

// Every corner at every rate, the knobs at their stops.
void extremes(Suite& s) {
    double worst = 0.0;
    bool finite = true;
    for (double fs : {44100.0, 96000.0, 192000.0}) {
        for (int i = 0; i < air::kAirFreqCount; ++i) {
            for (float q : {0.3f, 1.4f}) {
                auto p = measuring(s, fs, 2,
                                   {{"g_air", 15.0f}, {"g2k5", -4.5f}, {"air_freq", static_cast<float>(i)},
                                    {"high_q_law", 1.0f}, {"high_q", q}});
                const Chans y = measure::render(*p, measure::noise(fs, -12.0, 0.2, 11, 2));
                for (const auto& ch : y)
                    for (float v : ch) {
                        finite &= std::isfinite(v);
                        worst = std::fmax(worst, std::fabs(v));
                    }
            }
        }
    }
    s.check("air at every corner, 44.1 to 192 kHz, Q at both stops: output finite and bounded", worst,
            s.bar("extremes.max_abs"), finite && worst <= s.bar("extremes.max_abs"), "FS");
}

}  // namespace

// Above 0.2 fs the air shelf takes the fitted design (20 kHz here), so the
// golden files hold it.
measure::Config air_golden_config() {
    return {{"g40", 3.0f}, {"g160", -2.0f}, {"g650", 1.0f}, {"g2k5", 2.0f}, {"g_air", 6.0f}, {"air_freq", 4.0f},
            {"output", -2.0f}};
}

int air(const measure::Args& args) {
    Suite s("air", [] { return make_air(); }, args);
    response(s);
    laws(s);
    controls(s);
    extremes(s);
    measure::check_common(s, air_golden_config(), {{"default", {}}, {"boosted", air_golden_config()}});
    return s.finish();
}

}  // namespace sonora::native::suites
