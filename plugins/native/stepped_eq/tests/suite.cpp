// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stepped EQ against its bars (quality.json, ADR-0408).
// - Response: the processor's gain at a tone against the analog prototypes of
//   its sections, built here from the table's frequencies and the Q law.
// - The law: the bell narrows as its gain rises, a cut mirrors a boost, the
//   outer bands' held Q overrides it, shelf and peak differ.
// - Switches turned while audio runs do not click.
// - The common checks (latency, non-finite, reset, denormals, zipper, golden,
//   CPU).
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "../src/design.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/measure/measure.h"
#include "sonora/native/stepped_eq.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

constexpr double kFs = 48000.0;

double db(double lin) { return 20.0 * std::log10(std::fmax(lin, 1e-30)); }

double tone_amp(const std::vector<float>& y, std::size_t from, double fs, double f) {
    const std::size_t n = y.size() - from;
    double re = 0.0, im = 0.0, wsum = 0.0;
    const double w0 = dsp::kTwoPi * f / fs;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(n));
        const double ph = w0 * static_cast<double>(from + i);
        re += w * y[from + i] * std::cos(ph);
        im -= w * y[from + i] * std::sin(ph);
        wsum += w;
    }
    return 2.0 * std::hypot(re, im) / wsum;
}

std::unique_ptr<Processor> prepared(const Suite& s, double fs, std::uint32_t channels, const Config& c) {
    auto p = s.make();
    measure::apply(*p, c);
    p->prepare(fs, 128, channels);
    return p;
}

double gain_at(const Suite& s, double fs, double f, const Config& c) {
    auto p = prepared(s, fs, 1, c);
    const double settle = std::fmax(0.5, 8.0 / f);
    const Chans y = measure::render(*p, measure::sine(fs, f, -30.0, settle + 1.0, 1));
    return db(tone_amp(y[0], static_cast<std::size_t>(settle * fs), fs, f)) + 30.0;
}

// ---- response ---------------------------------------------------------------------

struct Setting {
    const char* name;
    int step[stepped_eq::kBands];
    double gain[stepped_eq::kBands];
    bool low_shelf, high_shelf;
    int low_q, high_q;
};

const Setting kSettings[] = {
    {"low shelf +9 dB at 100 Hz", {3, 3, 3, 3}, {9, 0, 0, 0}, true, true, 0, 0},
    {"low peak +12 dB at 60 Hz", {2, 3, 3, 3}, {12, 0, 0, 0}, false, true, 0, 0},
    {"low mid -8 dB at 500 Hz", {3, 4, 3, 3}, {0, -8, 0, 0}, true, true, 0, 0},
    {"high mid +6 dB at 2.5 kHz", {3, 3, 2, 3}, {0, 0, 6, 0}, true, true, 0, 0},
    {"high shelf +8 dB at 7 kHz", {3, 3, 3, 2}, {0, 0, 0, 8}, true, true, 0, 0},
    {"all four, outer peaks, held Q", {3, 3, 3, 1}, {6, -4, 5, -6}, false, false, 2, 3},
    {"shelves at held Q 3", {3, 3, 3, 3}, {12, 0, 0, -9}, true, true, 4, 4},
};

Config config_of(const Setting& st) {
    return {{"low_freq", static_cast<float>(st.step[0])},
            {"low_gain", static_cast<float>(st.gain[0])},
            {"low_shape", st.low_shelf ? 0.0f : 1.0f},
            {"low_q", static_cast<float>(st.low_q)},
            {"lowmid_freq", static_cast<float>(st.step[1])},
            {"lowmid_gain", static_cast<float>(st.gain[1])},
            {"highmid_freq", static_cast<float>(st.step[2])},
            {"highmid_gain", static_cast<float>(st.gain[2])},
            {"high_freq", static_cast<float>(st.step[3])},
            {"high_gain", static_cast<float>(st.gain[3])},
            {"high_shape", st.high_shelf ? 0.0f : 1.0f},
            {"high_q", static_cast<float>(st.high_q)}};
}

double target_db(const Setting& st, double fs, double f) {
    using namespace stepped_eq;
    std::complex<double> h = 1.0;
    for (int b = 0; b < kBands; ++b) {
        const int q = b == 0 ? st.low_q : b == 3 ? st.high_q : 0;
        const bool shelf = (b == 0 && st.low_shelf) || (b == 3 && st.high_shelf);
        const Band v{kFreqs[b][st.step[b]], st.gain[b], kManualQ[q], q > 0 ? 1.0 : 0.0, shelf};
        h *= dsp::analog_response(band_spec(b, v, fs), f);
    }
    return db(std::abs(h));
}

void response(Suite& s) {
    const std::vector<double> rates = measure::quick() ? std::vector<double>{kFs}
                                                       : std::vector<double>{44100.0, kFs, 96000.0};
    const double freqs[] = {30.0, 80.0, 150.0, 500.0, 1000.0, 2500.0, 5000.0, 10000.0};
    for (const auto& st : kSettings) {
        for (double fs : rates) {
            double worst = 0.0;
            for (double f : freqs) {
                if (f > 0.25 * fs) continue;
                worst = std::fmax(worst, std::fabs(gain_at(s, fs, f, config_of(st)) - target_db(st, fs, f)));
            }
            char rate[32];
            std::snprintf(rate, sizeof rate, ", %.0f Hz", fs);
            s.check_le(std::string(st.name) + rate + ": worst distance from the analog design", worst,
                       s.bar("response.magnitude_db"), "dB");
        }
    }
}

// ---- the law ----------------------------------------------------------------------

void law(Suite& s) {
    // High mid at 1.5 kHz: what is left an octave above, as a share of the gain.
    auto skirt = [&](float g) {
        const Config c = {{"highmid_freq", 1.0f}, {"highmid_gain", g}};
        return gain_at(s, kFs, 3000.0, c) / gain_at(s, kFs, 1500.0, c);
    };
    const double narrowing = skirt(2.0f) - skirt(12.0f);
    s.check("proportional Q: share of the gain left an octave up, at 2 dB minus at 12 dB, at least", narrowing,
            s.bar("law.skirt_narrowing"), narrowing >= s.bar("law.skirt_narrowing"), "");
    double worst = 0.0;
    for (double f : {750.0, 1500.0, 3000.0}) {
        const double up = gain_at(s, kFs, f, {{"highmid_freq", 1.0f}, {"highmid_gain", 9.0f}});
        const double down = gain_at(s, kFs, f, {{"highmid_freq", 1.0f}, {"highmid_gain", -9.0f}});
        worst = std::fmax(worst, std::fabs(up + down));
    }
    s.check_le("a 9 dB cut mirrors a 9 dB boost: worst sum", worst, s.bar("law.cut_mirror_db"), "dB");

    // Low band as a peak at 100 Hz: held Q 0.5 is wider than held Q 3.
    auto octave_up = [&](float q) {
        return gain_at(s, kFs, 200.0, {{"low_shape", 1.0f}, {"low_gain", 12.0f}, {"low_q", q}});
    };
    const double spread = octave_up(1.0f) - octave_up(4.0f);
    s.check("low band Q switch: gain an octave up at Q 0.5 minus at Q 3, at least", spread,
            s.bar("law.manual_q_skirt_db"), spread >= s.bar("law.manual_q_skirt_db"), "dB");

    const double shelf = gain_at(s, kFs, 25.0, {{"low_gain", 9.0f}});
    const double peak = gain_at(s, kFs, 25.0, {{"low_gain", 9.0f}, {"low_shape", 1.0f}});
    s.check("low +9 dB at 100 Hz, shelf: gain at 25 Hz at least", shelf, s.bar("shape.shelf_floor_db"),
            shelf >= s.bar("shape.shelf_floor_db"), "dB");
    s.check_le("low +9 dB at 100 Hz, peak: gain at 25 Hz", peak, s.bar("shape.peak_floor_db"), "dB");
}

// ---- flat, output, stereo ---------------------------------------------------------

void flat_and_stereo(Suite& s) {
    double worst = 0.0;
    for (double f : {30.0, 200.0, 1000.0, 5000.0, 12000.0})
        worst = std::fmax(worst, std::fabs(gain_at(s, kFs, f, {})));
    s.check_le("defaults: worst |gain|, 30 Hz to 12 kHz", worst, s.bar("flat_db"), "dB");
    s.check_le("output +6 dB: gain error", std::fabs(gain_at(s, kFs, 1000.0, {{"output", 6.0f}}) - 6.0),
               s.bar("flat_db"), "dB");
    {
        auto p = prepared(s, kFs, 1, {{"lowmid_gain", 9.0f}});
        const Chans y = measure::render(*p, measure::sine(kFs, 1000.0, 0.0, 2.0, 1));
        s.check_le("0 dBFS 1 kHz through a 9 dB boost: THD+N", measure::thdn_db(y[0], 24000, kFs, 1000.0),
                   s.bar("linear_thdn_db"), "dB");
    }
    Chans x = measure::noise(kFs, -12.0, 0.5, 7, 1);
    x.push_back(x[0]);
    const Config c = {{"low_gain", 8.0f}, {"high_gain", -6.0f}};
    auto st = prepared(s, kFs, 2, c);
    auto mo = prepared(s, kFs, 1, c);
    const Chans ys = measure::render(*st, x);
    const Chans ym = measure::render(*mo, {x[0]});
    double diff = 0.0;
    for (std::size_t i = 0; i < ym[0].size(); ++i)
        diff = std::fmax(diff, std::fabs(static_cast<double>(ys[1][i]) - ym[0][i]));
    s.check_le("stereo channel against the mono render of the same signal: max |difference|", diff, 0.0, "FS");
}

// ---- what each control says -------------------------------------------------------

// At 44.1 kHz, where the top steps are closest to Nyquist. A bell reads its
// gain at its frequency, a shelf half of it.
void frequencies(Suite& s) {
    using namespace stepped_eq;
    const char* const ids[kBands][3] = {{"low_freq", "low_gain", "low_shape"},
                                        {"lowmid_freq", "lowmid_gain", nullptr},
                                        {"highmid_freq", "highmid_gain", nullptr},
                                        {"high_freq", "high_gain", "high_shape"}};
    for (int b = 0; b < kBands; ++b) {
        double worst = 0.0;
        for (int step = 0; step < kSteps; ++step) {
            for (float g : {12.0f, -7.0f}) {
                Config c = {{ids[b][0], static_cast<float>(step)}, {ids[b][1], g}};
                if (ids[b][2] != nullptr) {
                    const double shelf = gain_at(s, 44100.0, kFreqs[b][step], c);
                    worst = std::fmax(worst, std::fabs(shelf - 0.5 * g));
                    c.push_back({ids[b][2], 1.0f});
                }
                worst = std::fmax(worst, std::fabs(gain_at(s, 44100.0, kFreqs[b][step], c) - g));
            }
        }
        s.check_le(std::string(ids[b][0]) + ": worst gain error at the number on the switch", worst,
                   s.bar("control_db"), "dB");
    }
}

// A bell of quality Q is at half its gain (in dB) at the two frequencies
// f0 (sqrt(1 + 1 / 4Q^2) -+ 1 / 2Q) (the cookbook's definition).
double edge_error(const Suite& s, double f0, double q, double gain, const Config& c) {
    double worst = 0.0;
    for (double side : {-1.0, 1.0}) {
        const double f = f0 * (std::sqrt(1.0 + 0.25 / (q * q)) + side * 0.5 / q);
        worst = std::fmax(worst, std::fabs(gain_at(s, kFs, f, c) - 0.5 * gain));
    }
    return worst;
}

void widths(Suite& s) {
    using namespace stepped_eq;
    double held = 0.0;
    for (int pos = 1; pos < kQPositions; ++pos) {
        const auto q = static_cast<float>(pos);
        held = std::fmax(held, edge_error(s, 100.0, kManualQ[pos], 12.0,
                                          {{"low_shape", 1.0f}, {"low_gain", 12.0f}, {"low_q", q}}));
        held = std::fmax(held, edge_error(s, 2500.0, kManualQ[pos], -9.0,
                                          {{"high_shape", 1.0f}, {"high_freq", 0.0f}, {"high_gain", -9.0f},
                                           {"high_q", q}}));
    }
    s.check_le("Q switch, peaks: worst error at the bandwidth edges of the number", held, s.bar("control_db"), "dB");
    double law = 0.0;
    for (float g : {4.0f, -8.0f, 12.0f})
        law = std::fmax(law, edge_error(s, 1500.0, law_q(g), g, {{"highmid_freq", 1.0f}, {"highmid_gain", g}}));
    s.check_le("auto Q: worst error at the law's bandwidth edges", law, s.bar("control_db"), "dB");
    // A shelf takes the number too (spec written here, not through band_spec).
    double shelf = 0.0;
    for (double f : {50.0, 70.0, 100.0, 140.0}) {
        const double want = db(std::abs(dsp::analog_response({dsp::Shape::LowShelf, 100.0, 3.0, 12.0}, f)));
        shelf = std::fmax(shelf, std::fabs(gain_at(s, kFs, f, {{"low_gain", 12.0f}, {"low_q", 4.0f}}) - want));
    }
    s.check_le("Q switch at 3, shelf: worst distance from a shelf of Q 3", shelf, s.bar("response.magnitude_db"), "dB");
}

// ---- switches ---------------------------------------------------------------------

void switches(Suite& s) {
    struct Turn {
        const char* id;
        float to;
    };
    const Turn turns[] = {{"low_freq", 0.0f},  {"low_shape", 1.0f},    {"low_q", 4.0f},
                          {"highmid_freq", 6.0f}, {"high_freq", 0.0f}, {"high_shape", 1.0f}};
    const Config boosted = {{"low_gain", 12.0f}, {"highmid_gain", 12.0f}, {"high_gain", 12.0f}};
    for (const Turn& t : turns) {
        auto p = prepared(s, kFs, 2, boosted);  // zipper_tone is stereo
        const std::uint32_t index = measure::param_index(*p, t.id);
        const Chans y = measure::render(*p, measure::zipper_tone(kFs, 1.0, -18.0), {{24000, index, t.to}});
        s.check_le(std::string("switch ") + t.id + " turned over a 100 Hz tone: residue above 5 kHz",
                   measure::to_db(measure::hf_residue_peak(y[0], kFs, 12000)), s.bar("switch_click_dbfs"), "dBFS");
    }
}

}  // namespace

measure::Config stepped_eq_golden_config() {
    return {{"low_gain", 4.0f},  {"lowmid_gain", -3.0f}, {"highmid_gain", 6.0f},
            {"high_gain", 3.0f}, {"high_shape", 1.0f},   {"output", -1.0f}};
}

int stepped_eq(const measure::Args& args) {
    Suite s("stepped_eq", [] { return make_stepped_eq(); }, args);
    response(s);
    frequencies(s);
    widths(s);
    law(s);
    flat_and_stereo(s);
    switches(s);
    measure::check_common(s, stepped_eq_golden_config(), {{"default", {}}, {"all boosted", stepped_eq_golden_config()}});
    return s.finish();
}

}  // namespace sonora::native::suites
