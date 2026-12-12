// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Open voicing (ADR-0369) against its bars (quality.json "open").
// - Harmonics: at -12 dBFS and the default drive (+6 dB), H2 and H3 each sit
//   in a band under the fundamental and fall with order: the soft
//   saturation the voicing exists for. The Classic voicing has H2 at the
//   numerical floor and holds that in suite.cpp.
// - Shape, at eco and standard: the flat-top share (about half the samples
//   within 3 % of the peak at drive +12 dB, Classic 39 %: reported, not a
//   soft top), the step at the zero crossing, a peak under full scale at
//   drive 12 dB, and no DC (the bias leaves none).
// - Aliasing at 5, 8 and 19 kHz in eco and standard (the quality a new
//   instance opens in), high at 19 kHz.
// - The processor against the same chain in double at 512 substeps a
//   sample, bias, DC blocker and ceiling included.
// - A saved state without the parameter loads Classic, bit for bit.
// - Latency in every Open configuration, and the golden render.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/oversampling.h"
#include "sonora/dsp/tape.h"
#include "sonora/dsp/tape_voicing.h"
#include "sonora/native/state.h"
#include "sonora/native/tape.h"
#include "suite_open.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

const char* const kQualityIds[] = {"eco", "standard", "high"};

double db(double lin) { return 20.0 * std::log10(std::fmax(lin, 1e-20)); }

std::string fmt(const char* f, double a, double b = 0.0) {
    char buf[240];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}

// The chain under test alone: no bump, drive and output at 0 dB unless the
// config says, Open voicing.
std::unique_ptr<Processor> open_chain(const Suite& s, double fs, std::uint32_t channels, const Config& c) {
    auto p = s.make();
    measure::apply(*p, {{"voicing", 1.0f}, {"bump", 0.0f}, {"drive", 0.0f}, {"output", 0.0f}});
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

// Harmonic levels 2..count in dBc by single-bin DFT over whole periods.
std::vector<double> harmonics_dbc(const std::vector<float>& y, std::size_t from, double fs, double f0, int count) {
    const std::size_t period_n = static_cast<std::size_t>(std::round(fs / f0));
    const std::size_t len = (y.size() - from) / period_n * period_n;
    auto amp = [&](double f) {
        std::complex<double> acc = 0.0;
        for (std::size_t n = 0; n < len; ++n)
            acc += static_cast<double>(y[from + n]) * std::polar(1.0, -dsp::kTwoPi * f * static_cast<double>(n) / fs);
        return std::abs(acc) * 2.0 / static_cast<double>(len);
    };
    const double a1 = amp(f0);
    std::vector<double> out;
    for (int h = 2; h <= count; ++h) out.push_back(db(amp(f0 * h) / a1));
    return out;
}

// ---- harmonics, THD ------------------------------------------------------------------

void harmonics(Suite& s) {
    const double fs = 48000.0;
    const double h2_lo = s.bar("open.h2_min_dbc"), h2_hi = s.bar("open.h2_max_dbc");
    const double h3_lo = s.bar("open.h3_min_dbc"), h3_hi = s.bar("open.h3_max_dbc");
    const double r_lo = s.bar("open.h2_to_h3_min_db"), r_hi = s.bar("open.h2_to_h3_max_db");
    const double h4_gap = s.bar("open.h4_below_h2_db");
    const double thd_lo = s.bar("open.thd_nominal_min_pct"), thd_hi = s.bar("open.thd_nominal_pct");
    json::Value rows = json::Value::array();
    for (int q = 0; q < 3; ++q) {
        // Quick mode: eco (the default) and standard.
        if (measure::quick() && q == 2) continue;
        auto p = open_chain(s, fs, 1, {{"quality", static_cast<float>(q)}, {"drive", 6.0f}});
        const Chans x = measure::sine(fs, 1000.0, -12.0, 1.5, 1);
        const Chans y = aligned(*p, x);
        const std::size_t from = static_cast<std::size_t>(0.5 * fs);
        const auto h = harmonics_dbc(y[0], from, fs, 1000.0, 5);
        const double thd = 100.0 * std::pow(10.0, measure::thdn_db(y[0], from, fs, 1000.0) / 20.0);
        const std::string at = std::string(", -12 dBFS, drive 6 dB, ") + kQualityIds[q];
        s.check("Open: H2 at 1 kHz" + at, h[0], h2_hi, h[0] >= h2_lo && h[0] <= h2_hi, "dBc",
                fmt("band %.0f to %.0f dBc", h2_lo, h2_hi));
        s.check("Open: H3 at 1 kHz" + at, h[1], h3_hi, h[1] >= h3_lo && h[1] <= h3_hi, "dBc",
                fmt("band %.0f to %.0f dBc", h3_lo, h3_hi));
        s.check("Open: H2 relative to H3" + at, h[0] - h[1], r_hi, h[0] - h[1] >= r_lo && h[0] - h[1] <= r_hi, "dB",
                fmt("band %.0f to %.0f dB", r_lo, r_hi));
        s.check_le("Open: H4 relative to H2 (they fall with order)" + at, h[2] - h[0], h4_gap, "dB");
        s.check("Open: THD+N at 1 kHz" + at, thd, thd_hi, thd >= thd_lo && thd <= thd_hi, "%",
                fmt("band %.3g-%.3g %%", thd_lo, thd_hi));
        json::Value r = json::Value::array();
        r.push(json::Value::integer(q));
        for (double v : {h[0], h[1], h[2], h[3], thd}) r.push(json::Value::number_float(static_cast<float>(v)));
        rows.push(r);
    }
    s.data().set("open_quality_h2_h3_h4_h5_thdn", rows);
}

// ---- shape: flat top, crossover, peak, DC ----------------------------------------------

void shape(Suite& s) {
    const double fs = 48000.0;
    const double flat_bar = s.bar("open.flat_top_max_fraction"), step_bar = s.bar("open.crossover_max_step");
    const double peak_bar = s.bar("open.max_abs"), dc_bar = s.bar("open.dc_max_fs");
    // 100 Hz at 0 dBFS, drive 12 dB, eco and standard (the default): the
    // hardest case of the old model (Classic: 39 % of the samples within 3 %
    // of the peak, a 0.064 FS step through the crossing).
    for (int q : {0, 1}) {
    const std::string at = std::string(", ") + kQualityIds[q];
    auto p = open_chain(s, fs, 1, {{"quality", static_cast<float>(q)}, {"drive", 12.0f}});
    const Chans y = aligned(*p, measure::sine(fs, 100.0, 0.0, 2.0, 1));
    const auto& v = y[0];
    const std::size_t from = static_cast<std::size_t>(1.0 * fs);
    double pk = 0.0, mean = 0.0;
    for (std::size_t i = from; i < v.size(); ++i) {
        pk = std::fmax(pk, std::fabs(v[i]));
        mean += v[i];
    }
    mean /= static_cast<double>(v.size() - from);
    std::size_t flat = 0;
    for (std::size_t i = from; i < v.size(); ++i) flat += std::fabs(v[i]) >= 0.97 * pk ? 1 : 0;
    // The step through the crossing: the largest sample-to-sample change
    // where |y| is under a tenth of the peak.
    double step = 0.0;
    for (std::size_t i = from + 1; i < v.size(); ++i)
        if (std::fabs(v[i]) < 0.1 * pk || std::fabs(v[i - 1]) < 0.1 * pk)
            step = std::fmax(step, std::fabs(static_cast<double>(v[i]) - v[i - 1]));
    // Reported as measured, not a soft top: about half the samples sit within
    // 3 % of the peak at +12 dB (Classic 39 %), so the bar holds that
    // figure and no more (ADR-0369).
    s.check_le("Open: share of samples within 3 % of the peak (47 % at drive +12 dB, Classic 39 %, not a soft top), 100 Hz, 0 dBFS" + at,
               static_cast<double>(flat) / static_cast<double>(v.size() - from), flat_bar, "ratio");
    s.check_le("Open: largest step through the zero crossing, 100 Hz, 0 dBFS, drive 12 dB" + at, step, step_bar, "FS");
    s.check_le("Open: |DC| after 1 s, 100 Hz, 0 dBFS, drive 12 dB" + at, std::fabs(mean), dc_bar, "FS");
    s.check_le("Open: peak, 100 Hz sine, 0 dBFS, drive 12 dB, output 0 dB" + at, pk, peak_bar, "FS");
    }
    // Sine and noise at 0 dBFS, both channels, drive 12 dB, output 0 dB, with
    // the head bump off, at its default and full.
    for (float bump : {0.0f, 50.0f, 100.0f}) {
        double worst = 0.0;
        for (int q : {0, 1}) {
            if (measure::quick() && q == 0) continue;  // quick: the default, standard
            for (bool noisy : {false, true}) {
                auto pp = open_chain(s, fs, 2, {{"quality", static_cast<float>(q)}, {"drive", 12.0f}, {"bump", bump}});
                const Chans in = noisy ? measure::noise(fs, 0.0, 1.0, 7u, 2) : measure::sine(fs, 60.0, 0.0, 1.0, 2);
                for (const auto& c : measure::render(*pp, in))
                    for (float x : c) worst = std::fmax(worst, std::fabs(x));
            }
        }
        const std::string what = fmt("Open: peak, sine and noise at 0 dBFS, drive 12 dB, output 0 dB, bump %.0f %%", bump);
        // The bump is behind the ceiling: held at its default and off, and
        // reported at full, where its 3 dB boost can lift a low peak over it.
        if (bump < 100.0f) s.check_le(what, worst, peak_bar, "FS");
        else s.info(what, worst, "FS");
    }
}

// ---- aliasing ---------------------------------------------------------------------------

// Non-harmonic energy of a -6 dBFS sine at 5, 8 and 19 kHz, drive 0 and 12
// dB, in each quality; the bar of each row is its own measured figure plus
// a margin (quality.json open.aliasing.<quality>.<tone>_drive<n>): the
// pre-emphasised highs at +12 dB drive fold at 2x and 4x, and the report
// says by how much.
void aliasing(Suite& s) {
    const double fs = 48000.0;
    json::Value rows = json::Value::array();
    for (int q = 0; q < 3; ++q) {
        for (const auto& [tone, name] : {std::pair<double, const char*>{5011.0, "5k"}, {7993.0, "8k"}, {19001.0, "19k"}}) {
            // High (8x) at 19 kHz only: it is the quality for bright material, and
            // the lower tones are far under any bar at 4x.
            if (q == 2 && tone < 10000.0) continue;
            for (double drive : {0.0, 12.0}) {
                auto p = open_chain(s, fs, 1, {{"quality", static_cast<float>(q)}, {"drive", static_cast<float>(drive)}});
                const Chans y = aligned(*p, measure::sine(fs, tone, -6.0, 1.5, 1));
                const double a = measure::alias_dbc(y[0], static_cast<std::size_t>(0.6 * fs), fs, tone);
                const std::string key = std::string("open.aliasing.") + kQualityIds[q] + "." + name + "_drive" +
                                        std::to_string(static_cast<int>(drive));
                s.check_le(std::string("Open: aliasing, ") + kQualityIds[q] + fmt(", %.0f Hz, -6 dBFS, ", tone) +
                               fmt("drive %.0f dB", drive),
                           a, s.bar(key), "dBc");
                json::Value row = json::Value::array();
                for (double v : {static_cast<double>(q), tone, drive, a}) row.push(json::Value::number_float(static_cast<float>(v)));
                rows.push(row);
            }
        }
    }
    s.data().set("open_aliasing_q_tone_drive_dbc", rows);
}

// ---- against the 512-substep reference --------------------------------------------------

// The Open chain in double with the tape model at 512 substeps a sample:
// the bias added to the field, the loop resting there, its rest
// magnetisation off, the small-signal normalisation, the ceiling and the DC
// blocker at the oversampled rate, then the head bump after the
// oversampler. Nothing is shared with the processor but the headers' types.
std::vector<float> open_reference(const std::vector<float>& x, double fs, std::uint32_t factor, double drive_db,
                                  double bump_pct = 0.0) {
    const dsp::TapeVoicing v = dsp::tape_open_voicing();
    const double os_rate = fs * factor;
    dsp::Oversampler os;
    os.prepare(factor, 1, 128, std::fmin(0.4535, 20000.0 / fs));
    dsp::TapeHysteresis h;
    h.set_params(v.ja);
    h.set_rest_field(v.bias);
    h.reset();
    const double rest_m = h.magnetisation();
    const double tau = dsp::tape_eq_tau(dsp::TapeSpeed::Ips15, dsp::TapeEq::Nab) * v.emphasis_scale;
    dsp::OnePoleZero pre = dsp::design_matched_one_pole(1.0 / (dsp::kTwoPi * tau), dsp::kTapePreemphasisLimitHz, os_rate);
    dsp::OnePoleInverse de = dsp::invert(pre);
    dsp::OnePoleZero lp = dsp::design_matched_one_pole(0.0, dsp::tape_head_loss_corner_hz(dsp::TapeSpeed::Ips15), os_rate);
    dsp::TapeDcBlocker dc;
    dc.design(v.dc_hz, os_rate);
    const double scale = dsp::db_to_gain(drive_db) * v.field_scale;
    const double norm = 1.0 / (h.rest_susceptibility() * v.field_scale);
    dsp::FilterSpec spec;
    spec.shape = dsp::Shape::BandPass;
    spec.freq_hz = dsp::tape_bump_hz(dsp::TapeSpeed::Ips15);
    spec.q = dsp::kTapeBumpQ;
    const dsp::BiquadCoeffs bump = dsp::design_matched(spec, fs);
    dsp::BiquadState bump_state;
    const double bump_gain = (dsp::db_to_gain(dsp::kTapeBumpMaxDb) - 1.0) * 0.01 * bump_pct;
    std::vector<float> y(x.size() + os.latency() + 256, 0.0f), in = x, blk(128), out(128);
    in.resize(y.size(), 0.0f);
    for (std::size_t b = 0; b + 128 <= in.size(); b += 128) {
        for (int k = 0; k < 128; ++k) blk[k] = static_cast<float>(in[b + k] * scale);
        double* u = os.up(0, blk.data(), 128);
        for (std::uint32_t i = 0; i < 128 * factor; ++i) {
            const double m = h.tick_with(pre.tick(u[i]) + v.bias, 512);
            u[i] = dc.tick(dsp::tape_soft_ceiling(norm * lp.tick(de.tick(m - rest_m)), v.ceiling));
        }
        os.down(0, out.data(), 128);
        for (int k = 0; k < 128; ++k) {
            const double w = out[k];
            y[b + k] = static_cast<float>(w + bump_gain * bump_state.tick(bump, w));
        }
    }
    y.erase(y.begin(), y.begin() + os.latency());
    y.resize(x.size());
    return y;
}

void against_reference(Suite& s) {
    const double bar = s.bar("open.reference.max_error");
    const double eco_hf = s.bar("open.reference.eco_hf_max_error");
    const double fs = 48000.0;
    json::Value rows = json::Value::array();
    for (int q = 0; q < (measure::quick() ? 1 : 3); ++q) {
        const std::uint32_t factor = std::array<std::uint32_t, 3>{2, 4, 8}[q];
        for (const auto& [f, level, drive] : {std::tuple<double, double, double>{1000.0, -12.0, 12.0},
                                              {8000.0, -12.0, 12.0}, {15000.0, -18.0, 18.0}, {100.0, 0.0, 12.0}}) {
            if (measure::quick() && f != 1000.0 && f != 8000.0) continue;
            auto p = open_chain(s, fs, 1, {{"quality", static_cast<float>(q)}, {"drive", static_cast<float>(drive)}});
            // Quick mode: 0.12 s (the 512-substep reference is the slow part).
            const Chans x = measure::sine(fs, f, level, measure::quick() ? 0.12 : 0.5, 1);
            const Chans y = aligned(*p, x);
            const auto ref = open_reference(x[0], fs, factor, drive);
            double worst = 0.0;
            for (std::size_t n = 0; n < x[0].size(); ++n)
                worst = std::fmax(worst, std::fabs(static_cast<double>(y[0][n]) - static_cast<double>(ref[n])));
            s.check_le(fmt("Open: processor against the reference chain, %.0f Hz, ", f) + kQualityIds[q] +
                           fmt(", %.0f dBFS, drive %.0f dB: max |difference|", level, drive),
                       worst, q == 0 && f > 8000.0 ? eco_hf : bar, "FS");
            json::Value r = json::Value::array();
            r.push(json::Value::integer(q));
            r.push(json::Value::number_float(static_cast<float>(f)));
            r.push(json::Value::number_float(static_cast<float>(worst)));
            rows.push(r);
        }
    }
    s.data().set("open_reference_quality_f_error", rows);
}

void golden_against_reference(Suite& s) {
    const double bar = s.bar("open.reference.max_error");
    Config c = tape_open_golden_config();
    float drive = 0.0f, bump = 0.0f;
    for (const auto& [id, v] : c) {
        if (std::string(id) == "drive") drive = v;
        if (std::string(id) == "bump") bump = v;
    }
    for (double fs : measure::kRates) {
        if (measure::quick() && fs != 44100.0) continue;
        auto p = open_chain(s, fs, 2, c);
        // The noise burst and the start of the sweep: 0.12 s, as the Classic
        // check takes 0.32 s of the same input.
        const Chans x = measure::golden_input(fs, 0.12);
        const Chans y = aligned(*p, x);
        const auto ref = open_reference(x[0], fs, 4, drive, bump);
        double worst = 0.0;
        for (std::size_t n = 0; n < x[0].size(); ++n)
            worst = std::fmax(worst, std::fabs(static_cast<double>(y[0][n]) - static_cast<double>(ref[n])));
        s.check_le(fmt("Open: golden programme against the reference chain, standard, %.0f Hz: max |difference|", fs), worst,
                   bar, "FS");
    }
}

// ---- saved state -------------------------------------------------------------------------

std::vector<float> render_once(Processor& p, double fs) {
    p.prepare(fs, 128, 2);
    return measure::render(p, measure::golden_input(fs, 0.3))[0];
}

// A session saved before ADR-0369 has no "voicing" (and a quality it
// stored): it loads Classic and sounds as it did, bit for bit; a new
// instance opens Open.
void saved_state(Suite& s) {
    const double fs = 48000.0;
    std::string err;
    auto old = make_tape();
    const bool ok = load_state(*old, R"({"processor":"org.sonora.tape","state_version":1,"params":{"drive":9,"output":-3,"quality":1,"bump":60}})", err);
    s.check("saved state without 'voicing' loads", ok ? 1.0 : 0.0, 1.0, ok, "", err);
    s.check("saved state without 'voicing' is Classic", old->param(native::tape::kVoicing), 0.0, old->param(native::tape::kVoicing) == 0.0f, "");
    auto fresh = make_tape();
    s.check("a new instance opens in Open", fresh->param(native::tape::kVoicing), 1.0, fresh->param(native::tape::kVoicing) == 1.0f, "");
    s.check("a new instance opens in standard quality (4x)", fresh->param(native::tape::kQuality), 1.0, fresh->param(native::tape::kQuality) == 1.0f, "");
    auto missing = make_tape();
    load_state(*missing, R"({"processor":"org.sonora.tape","state_version":1,"params":{"drive":9}})", err);
    s.check("a state without 'quality' keeps the old default, off", missing->param(native::tape::kQuality), 3.0, missing->param(native::tape::kQuality) == 3.0f, "");
    // The same settings set one by one with voicing = Classic.
    auto explicit_classic = make_tape();
    explicit_classic->set_param(native::tape::kVoicing, 0.0f);
    explicit_classic->set_param(native::tape::kDrive, 9.0f);
    explicit_classic->set_param(native::tape::kOutput, -3.0f);
    explicit_classic->set_param(native::tape::kQuality, 1.0f);
    explicit_classic->set_param(native::tape::kBump, 60.0f);
    const auto a = render_once(*old, fs), b = render_once(*explicit_classic, fs);
    std::size_t differ = 0;
    for (std::size_t i = 0; i < a.size(); ++i) differ += a[i] != b[i] ? 1 : 0;
    s.check("saved state without 'voicing' renders as Classic, bit for bit: samples that differ", static_cast<double>(differ), 0.0,
            differ == 0 && !a.empty(), "samples");
}

// ---- latency ------------------------------------------------------------------------------

void latency(Suite& s) {
    std::vector<std::pair<std::string, Config>> cfg;
    for (int q = 0; q < 4; ++q) {
        // Quick mode: standard (the default) and off; eco and high differ
        // from them as the Classic rows show.
        if (measure::quick() && (q == 0 || q == 2)) continue;
        const Config base = {{"voicing", 1.0f}, {"quality", static_cast<float>(q)}, {"speed", 2.0f}, {"bump", 0.0f}};
        const std::string n = std::string("Open, ") + (q < 3 ? kQualityIds[q] : "off");
        cfg.push_back({n + ", motion off", base});
        Config m = base;
        m.push_back({"motion", 1.0f});
        m.push_back({"wow", 0.0f});
        m.push_back({"flutter", 0.0f});
        cfg.push_back({n + ", motion on, wow 0, flutter 0", m});
    }
    measure::check_latency(s, cfg);
}

}  // namespace

measure::Config tape_open_golden_config() {
    return {{"voicing", 1.0f}, {"drive", 6.0f}, {"output", 0.0f}, {"speed", 1.0f}, {"eq", 0.0f}, {"bump", 60.0f}, {"quality", 1.0f}};
}

void open_voicing(Suite& s) {
    harmonics(s);
    shape(s);
    aliasing(s);
    against_reference(s);
    golden_against_reference(s);
    saved_state(s);
    latency(s);
}

}  // namespace sonora::native::suites
