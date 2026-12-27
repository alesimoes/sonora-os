// SPDX-License-Identifier: GPL-3.0-or-later
//
// The de-esser as a new insert opens (relative detection, shelf cut;
// ADR-0390): the same reduction at any track level, the shape of the cut, what
// "listen removed" plays, the wide mode's distortion, the two meters, and
// that a state written before these parameters existed keeps the old sound.
//
// The voice is synthetic: a 200 Hz harmonic tone through three formants for
// the vowels, noise from 5 to 9 kHz, 9 dB under them, for the esses.
#include "relative_checks.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/native/deesser.h"
#include "sonora/native/processor_base.h"
#include "sonora/native/state.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

constexpr double kTwoPi = 6.283185307179586;

Config with(Config c, const Config& more) {
    c.insert(c.end(), more.begin(), more.end());
    return c;
}

std::unique_ptr<Processor> ready(const Suite& s, double fs, const Config& c) {
    auto p = s.make();
    measure::apply(*p, c);
    p->prepare(fs, 128, 2);
    return p;
}

void scale_to_rms(std::vector<float>& x, double target_db) {
    const double g = std::pow(10.0, target_db / 20.0) / measure::rms(x);
    for (float& v : x) v = static_cast<float>(v * g);
}

std::vector<float> vowel(double fs, double seconds) {
    constexpr double kF0 = 200.0;
    constexpr double kFormants[][2] = {{700.0, 130.0}, {1200.0, 110.0}, {2600.0, 160.0}};
    std::vector<float> x(static_cast<std::size_t>(seconds * fs), 0.0f);
    for (int k = 1; k * kF0 < 10000.0; ++k) {
        const double f = k * kF0;
        double a = 0.0;
        for (const auto& fm : kFormants) {
            const double r = f / fm[0];
            a += (fm[0] < 1000.0 ? 1.0 : 0.5) / std::abs(std::complex<double>(1.0 - r * r, fm[1] * f / (fm[0] * fm[0])));
        }
        a /= k;  // the source's slope with the lips' radiation
        const double phase = 0.3 * k * k;
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] += static_cast<float>(a * std::sin(kTwoPi * f * static_cast<double>(i) / fs + phase));
    }
    scale_to_rms(x, -12.0);
    return x;
}

std::vector<float> ess(double fs, double seconds) {
    std::vector<float> x = measure::noise(fs, 0.0, seconds, 11, 1)[0];
    for (const bool high_pass : {true, false}) {
        dsp::FilterSpec spec[5];
        const int n = dsp::butterworth_sections(4, high_pass, high_pass ? 5000.0 : 9000.0, spec);
        for (int k = 0; k < n; ++k) {
            const dsp::BiquadCoeffs c = dsp::design_matched(spec[k], fs);
            dsp::BiquadState st;
            for (float& v : x) v = static_cast<float>(st.tick(c, v));
        }
    }
    const auto fade = static_cast<std::size_t>(0.005 * fs);
    for (std::size_t i = 0; i < fade; ++i) {
        const auto g = static_cast<float>(static_cast<double>(i) / static_cast<double>(fade));
        x[i] *= g;
        x[x.size() - 1 - i] *= g;
    }
    scale_to_rms(x, -21.0);
    return x;
}

struct Voice {
    Chans x;
    std::size_t vowel_n, ess_n;  // vowel, ess, vowel
};

Voice voice(double fs, double peak_db) {
    const std::vector<float> v = vowel(fs, 0.3), e = ess(fs, 0.15);
    std::vector<float> all = v;
    all.insert(all.end(), e.begin(), e.end());
    all.insert(all.end(), v.begin(), v.end());
    const double g = std::pow(10.0, peak_db / 20.0) / measure::peak(all);
    for (float& s : all) s = static_cast<float>(s * g);
    return {{all, all}, v.size(), e.size()};
}

double change_db(const Chans& y, const Chans& x, std::size_t from, std::size_t to) {
    return measure::to_db(measure::rms(y[0], from, to) / measure::rms(x[0], from, to));
}

// Amplitude at f over [from, from + n), n a whole number of its cycles.
double tone_amp(const std::vector<float>& y, double f, double fs, std::size_t from, std::size_t n) {
    std::complex<double> acc = 0.0;
    for (std::size_t i = 0; i < n; ++i)
        acc += static_cast<double>(y[from + i]) * std::polar(1.0, -kTwoPi * f * static_cast<double>(from + i) / fs);
    return 2.0 * std::abs(acc) / static_cast<double>(n);
}

void add(Chans& x, const Chans& more) {
    for (std::size_t c = 0; c < x.size(); ++c)
        for (std::size_t i = 0; i < x[c].size(); ++i) x[c][i] += more[c][i];
}

void level_independence(Suite& s) {
    for (double fs : measure::kRates) {
        double least = 1e9, most = -1e9, vowel_worst = 0.0;
        for (double level : {-6.0, -18.0, -30.0, -42.0}) {
            const Voice v = voice(fs, level);
            auto p = ready(s, fs, deesser_start_config());
            const Chans y = measure::render(*p, v.x);
            const std::size_t e0 = v.vowel_n, e1 = e0 + v.ess_n;
            const double cut = -change_db(y, v.x, e0, e1);
            least = std::fmin(least, cut);
            most = std::fmax(most, cut);
            vowel_worst = std::fmax(vowel_worst, std::fabs(change_db(y, v.x, 0, e0)));
            vowel_worst = std::fmax(vowel_worst, std::fabs(change_db(y, v.x, e1, v.x[0].size())));
        }
        const std::string at = ", " + std::to_string(static_cast<int>(fs)) + " Hz";
        s.check("new insert, untouched: cut of the esses, voice at -6 to -42 dBFS, least" + at, least,
                s.bar("relative.ess_db"), least >= s.bar("relative.ess_db"), "dB");
        s.check_le("the same, spread over the four levels" + at, most - least, s.bar("relative.level_spread_db"), "dB");
        s.check_le("the same, level change of the vowels, worst" + at, vowel_worst, s.bar("relative.vowel_db"), "dB");
    }
}

void shelf_shape(Suite& s) {
    // A 12 kHz tone holds the reduction at the range, 10 dB; probes 40 dB
    // under it read the filter.
    const Config cfg = with(deesser_start_config(), {{"sensitivity", -30.0f}, {"ratio", 20.0f}, {"range", 10.0f}});
    for (double fs : measure::kRates) {
        Chans x = measure::sine(fs, 12000.0, -12.0, 1.0);
        for (double f : {3250.0, 9750.0, 16000.0}) add(x, measure::sine(fs, f, -52.0, 1.0));
        auto p = ready(s, fs, cfg);
        const Chans y = measure::render(*p, x);
        const auto from = static_cast<std::size_t>(0.6 * fs), n = static_cast<std::size_t>(0.2 * fs);
        const auto cut = [&](double f) {
            return -measure::to_db(tone_amp(y[0], f, fs, from, n) / tone_amp(x[0], f, fs, from, n));
        };
        const std::string at = ", " + std::to_string(static_cast<int>(fs)) + " Hz";
        for (double f : {9750.0, 16000.0})
            s.check_le("shelf at 10 dB of reduction: |cut - 10| at " + std::to_string(static_cast<int>(f)) + " Hz" + at,
                       std::fabs(cut(f) - 10.0), s.bar("relative.shelf_db"), "dB");
        s.check_le("shelf at 10 dB of reduction: |cut| an octave under FREQUENCY" + at, std::fabs(cut(3250.0)),
                   s.bar("relative.below_db"), "dB");
    }
}

void identity(Suite& s) {
    double worst = 0.0;
    for (double fs : measure::kRates) {
        for (double f : {100.0, 1900.0, 4000.0, 6500.0, 9000.0, 15000.0}) {
            auto p = ready(s, fs, with(deesser_start_config(), {{"ratio", 1.0f}}));
            const Chans x = measure::sine(fs, f, -6.0, 0.15);
            const Chans y = measure::render(*p, x);
            worst = std::fmax(worst, std::fabs(change_db(y, x, static_cast<std::size_t>(0.05 * fs), x[0].size())));
        }
    }
    s.check_le("relative, shelf: magnitude with no reduction", worst, s.bar("deesser.identity_db"), "dB");
}

void removed_is_the_difference(Suite& s) {
    const double fs = 48000.0;
    const Voice v = voice(fs, -6.0);
    const std::pair<const char*, Config> cuts[] = {
        {"shelf", {}}, {"bell", {{"shape", 0.0f}}}, {"wide", {{"mode", 1.0f}}}};
    for (const auto& [name, more] : cuts) {
        const Config cfg = with(deesser_start_config(), more);
        auto kept = ready(s, fs, cfg);
        auto taken = ready(s, fs, with(cfg, {{"listen_removed", 1.0f}}));
        const Chans a = measure::render(*kept, v.x), b = measure::render(*taken, v.x);
        std::vector<float> rest(a[0].size());
        for (std::size_t i = 0; i < rest.size(); ++i)
            rest[i] = static_cast<float>(static_cast<double>(a[0][i]) + b[0][i] - v.x[0][i]);
        s.check_le(std::string("listen removed + output - input, ") + name,
                   measure::to_db(measure::rms(rest) / measure::rms(v.x[0])), s.bar("relative.removed_db"), "dB");
        const std::size_t e0 = v.vowel_n, e1 = e0 + v.ess_n;
        const double heard = measure::to_db(measure::rms(b[0], e0, e1));
        s.check(std::string("listen removed plays the esses, ") + name, heard, -40.0, heard > -40.0, "dBFS");
    }
}

void wide_distortion(Suite& s) {
    // A 1 kHz tone under a sustained sibilant: what the moving gain adds to it.
    const double fs = 48000.0;
    auto p = ready(s, fs, with(deesser_start_config(), {{"mode", 1.0f}}));
    Chans x = measure::sine(fs, 1000.0, -20.0, 1.5);
    add(x, measure::sine(fs, 7900.0, -20.0, 1.5));
    const Chans y = measure::render(*p, x);
    const auto from = static_cast<std::size_t>(0.5 * fs), n = static_cast<std::size_t>(fs);
    const double tone = tone_amp(y[0], 1000.0, fs, from, n);
    double worst = 0.0;
    for (double f : {2000.0, 3000.0, 4000.0}) worst = std::fmax(worst, tone_amp(y[0], f, fs, from, n));
    s.check_le("wide mode, 1 kHz tone under a sustained sibilant: worst harmonic", measure::to_db(worst / tone),
               s.bar("relative.wide_distortion_dbc"), "dBc");
}

void zipper(Suite& s) {
    // As zipper_sweeps in suite.cpp: a 2 kHz tone the detector sits on, the
    // bar 6 dB down with it. The parameter moves once per 128 frames, as a
    // host sends it.
    const double fs = 48000.0;
    Chans x = measure::sine(fs, 2000.0, -12.0, 2.5);
    const auto fade = static_cast<std::size_t>(0.01 * fs);
    for (auto& ch : x)
        for (std::size_t i = 0; i < fade; ++i) ch[i] *= static_cast<float>(0.5 - 0.5 * std::cos(0.5 * kTwoPi * static_cast<double>(i) / static_cast<double>(fade)));
    const Config cfg = with(deesser_start_config(), {{"frequency", 2000.0f}, {"attack", 5.0f}});
    for (const char* id : {"sensitivity", "frequency", "range"}) {
        auto p = ready(s, fs, cfg);
        const std::uint32_t idx = measure::param_index(*p, id);
        const ParamInfo& info = p->descriptor().params[idx];
        std::vector<measure::Event> ev;
        const auto start = static_cast<std::uint64_t>(0.5 * fs);
        const double n0 = to_normalized(info, p->param(idx));
        for (std::uint64_t f = start; f < x[0].size(); f += 128) {
            // From where it stands up to 1, down to 0 and back, a range a second.
            double n = n0 + static_cast<double>(f - start) / fs;
            if (n > 1.0) n = std::fabs(2.0 - n);
            ev.push_back({f, idx, static_cast<float>(from_normalized(info, std::fmin(1.0, n)))});
        }
        const Chans y = measure::render(*p, x, ev);
        s.check_le(std::string("zipper (relative, shelf): sweep of '") + id + "', HF residue peak",
                   measure::to_db(measure::hf_residue_peak(y[0], fs, start)), s.bar("zipper_dbfs") - 6.0, "dBFS");
    }
}

void meters(Suite& s) {
    const double fs = 48000.0;
    const auto frame = [&](const Chans& x, plugin::TelemetrySnapshot& t) {
        auto p = ready(s, fs, with(deesser_start_config(), {{"link", 0.0f}}));
        measure::render(*p, x);
        auto* base = dynamic_cast<ProcessorBase*>(p.get());
        return base != nullptr && base->telemetry().read(t);
    };
    plugin::TelemetrySnapshot t;
    Chans right = measure::sine(fs, 8000.0, -20.0, 0.5);
    std::fill(right[0].begin(), right[0].end(), 0.0f);
    if (!frame(right, t)) {
        s.fail("no telemetry frame");
        return;
    }
    s.check("a sibilant on the right alone reads on the reduction meter", t.meters[0], 3.0, t.meters[0] > 3.0f, "dB");
    s.check("and stands over the trigger on the sibilance meter", t.meters[3], 6.0, t.meters[3] > 6.0f, "dB");
    if (!frame(measure::sine(fs, 200.0, -20.0, 0.5), t)) {
        s.fail("no telemetry frame");
        return;
    }
    s.check("a 200 Hz tone stands under the trigger", t.meters[3], 0.0, t.meters[3] < 0.0f, "dB");
    s.check("and is not reduced", t.meters[0], 0.1, t.meters[0] < 0.1f, "dB");
}

void old_state(Suite& s) {
    auto p = s.make();
    measure::apply(*p, deesser_start_config());
    std::string error;
    const bool loaded = load_state(
        *p, R"({"processor":"org.sonora.deesser","state_version":1,"params":{"threshold":-24,"mode":1}})", error);
    const bool legacy = p->param(deesser::kDetect) == 0.0f && p->param(deesser::kShape) == 0.0f &&
                        p->param(deesser::kListenRemoved) == 0.0f && p->param(deesser::kThreshold) == -24.0f &&
                        p->param(deesser::kMode) == 1.0f;
    s.check("a version 1 state loads as absolute and bell", loaded && legacy ? 1.0 : 0.0, 1.0, loaded && legacy, "",
            error);
    // A session stores only the values that were moved: the port default is
    // what an old one opens with, so it must be the old behaviour too.
    const Descriptor& d = p->descriptor();
    const bool defaults = d.params[deesser::kDetect].def == 0.0f && d.params[deesser::kShape].def == 0.0f &&
                          d.params[deesser::kListenRemoved].def == 0.0f && d.params[deesser::kMode].choice_count == 2;
    s.check("the port defaults are the old behaviour", defaults ? 1.0 : 0.0, 1.0, defaults, "");
}

}  // namespace

measure::Config deesser_start_config() { return {{"detect", 1.0f}, {"shape", 1.0f}}; }

void deesser_relative_checks(Suite& s) {
    level_independence(s);
    shelf_shape(s);
    identity(s);
    removed_is_the_difference(s);
    wide_distortion(s);
    zipper(s);
    meters(s);
    old_state(s);
}

}  // namespace sonora::native::suites
