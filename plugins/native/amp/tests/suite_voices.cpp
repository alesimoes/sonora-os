// SPDX-License-Identifier: GPL-3.0-or-later
#include "suite_voices.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "sonora/dsp/math.h"
#include "sonora/native/amp.h"
#include "sonora/native/state.h"

namespace sonora::native::suites::amp_voices {

namespace {

using measure::Chans;
using measure::Suite;

constexpr amp::Budget kRelaxed = {1.0e6, 2.0e6};
const char* const kNames[] = {"capture", "glass", "tweed", "crown", "molten"};
constexpr int kVoices = 4;

std::unique_ptr<Amp> amp_at(int voice, double fs, const measure::Config& config = {}) {
    auto p = make_amp_plugin();
    p->set_budget(kRelaxed);
    measure::set(*p, "voice", static_cast<float>(voice));
    measure::apply(*p, config);
    p->prepare(fs, 128, 2);
    return p;
}

std::string at(int voice, double fs) {
    return std::string(", ") + kNames[voice] + ", " + std::to_string(static_cast<int>(fs)) + " Hz";
}

double worst(const Chans& a, const Chans& b) {
    double m = a.size() == b.size() ? 0.0 : 1e9;
    for (std::size_t c = 0; c < a.size() && c < b.size(); ++c)
        for (std::size_t n = 0; n < a[c].size() && n < b[c].size(); ++n)
            m = std::max(m, static_cast<double>(std::fabs(a[c][n] - b[c][n])));
    return m;
}

double peak_of(const Chans& y) {
    double m = 0.0;
    for (const auto& c : y) m = std::max(m, measure::peak(c));
    return m;
}

bool finite(const Chans& y) {
    for (const auto& c : y)
        for (float v : c)
            if (!std::isfinite(v)) return false;
    return true;
}

// Three notes with their harmonics, not the chord the voices are levelled with.
Chans chord(double fs, double dbfs_peak, double seconds) {
    Chans x = measure::silence(fs, seconds);
    double peak = 0.0;
    for (std::size_t n = 0; n < x[0].size(); ++n) {
        double v = 0.0;
        for (double f0 : {110.0, 164.8, 220.0})
            for (int k = 1; k <= 10; ++k) v += std::sin(dsp::kTwoPi * f0 * k * static_cast<double>(n) / fs + k * k) / k;
        x[0][n] = static_cast<float>(v);
        peak = std::max(peak, std::fabs(v));
    }
    const auto g = static_cast<float>(dsp::db_to_gain(dbfs_peak) / peak);
    for (float& v : x[0]) v *= g;
    x[1] = x[0];
    return x;
}

// Under a first-order 4 kHz low-pass, about what a loudspeaker leaves.
double level_db(Amp& p, double fs, const Chans& x) {
    std::vector<float> y = measure::render(p, x)[0];
    const double a = std::exp(-dsp::kTwoPi * 4000.0 / fs);
    double z = 0.0;
    for (float& v : y) {
        z = v + a * (z - v);
        v = static_cast<float>(z);
    }
    return measure::to_db(measure::rms(y, static_cast<std::size_t>(0.2 * fs)));
}

}  // namespace

void old_sessions(Suite& s) {
    const double fs = 48000.0;
    const Chans x = measure::noise(fs, -12.0, 0.25, 31u);
    auto fresh = amp_at(0, fs);
    const Chans want = measure::render(*fresh, x);
    // As the last build saved it.
    auto old = make_amp_plugin();
    old->set_budget(kRelaxed);
    measure::set(*old, "voice", 3.0f);  // the state must put it back
    std::string err;
    const bool loaded = load_state(*old,
                                   R"({"processor":"org.sonora.amp","state_version":1,"params":)"
                                   R"({"bypass":0,"input":0,"output":0,"mix":100,"normalise":1}})",
                                   err);
    old->prepare(fs, 128, 2);
    s.check("a state from before the voices: loads, and plays the capture", loaded ? old->param(amp::kVoice) : 1.0, 0.0,
            loaded && old->param(amp::kVoice) == 0.0f && old->status().voice == amp::Voice::Capture, "", err);
    s.check_le("a state from before the voices: against a new insert, max |difference|",
               worst(want, measure::render(*old, x)), 0.0, "linear");
    auto moved = amp_at(0, fs, {{"gain", 9.0f}, {"bass", 0.0f}, {"treble", 10.0f}, {"master", 9.0f}, {"tight", 300.0f},
                                {"gate", -20.0f}, {"bright", 1.0f}, {"sag", 100.0f}});
    s.check_le("Capture ignores the voices' controls, max |difference|", worst(want, measure::render(*moved, x)), 0.0,
               "linear");
    s.check("make_amp() has none of them", make_amp()->descriptor().param_count, amp::kBaseParamCount,
            make_amp()->descriptor().param_count == amp::kBaseParamCount, "");
}

void sound_every_voice(Suite& s) {
    for (int v = 1; v <= kVoices; ++v) {
        for (double fs : measure::kRates) {
            if (measure::quick() && fs != 48000.0 && v != 1) continue;
            const std::string n = at(v, fs);
            auto p = amp_at(v, fs);
            s.check("the voice plays" + n, static_cast<double>(p->status().voice), v,
                    static_cast<int>(p->status().voice) == v && p->notice().empty(), "", p->notice());
            s.check_le("silence in, peak out" + n, peak_of(measure::render(*p, measure::silence(fs, 0.1))), 1e-9, "FS");
            const Chans x = measure::noise(fs, -12.0, 0.2, 17u);
            p->reset();
            const Chans y = measure::render(*p, x);
            p->reset();
            s.check_le("reset() starts over, max |difference|" + n, worst(y, measure::render(*p, x)), 0.0, "linear");
            measure::RenderOptions opt;
            opt.block = 37;
            p->reset();
            s.check_le("blocks of 37 against 128, max |difference|" + n, worst(y, measure::render(*p, x, {}, opt)), 0.0,
                       "linear");
            Chans left = x;
            std::fill(left[1].begin(), left[1].end(), 0.0f);
            p->reset();
            const Chans l = measure::render(*p, left);
            s.check_le("left only: peak on the right" + n, measure::peak(l[1]), 1e-9, "FS");
            s.check_le("left only: the left is what it was, max |difference|" + n, worst({y[0]}, {l[0]}), 0.0, "linear");
        }
        // Everything up, a full-scale input over it.
        const double fs = 48000.0;
        auto p = amp_at(v, fs, {{"input", 24.0f}, {"gain", 10.0f}, {"bass", 10.0f}, {"middle", 10.0f}, {"treble", 10.0f},
                                {"presence", 10.0f}, {"depth", 10.0f}, {"master", 10.0f}, {"sag", 100.0f},
                                {"bright", 1.0f}});
        const Chans y = measure::render(*p, measure::noise(fs, 0.0, 0.25, 3u));
        s.check("everything up at 0 dBFS: finite, and no block had to be silenced" + at(v, fs),
                static_cast<double>(p->nonfinite_blocks()), 0.0, finite(y) && p->nonfinite_blocks() == 0, "blocks");
        s.info("everything up at 0 dBFS: peak" + at(v, fs), measure::to_db(peak_of(y)), "dBFS");
    }
}

void voice_latency(Suite& s) {
    for (int v = 1; v <= kVoices; ++v) {
        for (double fs : measure::kRates) {
            if (measure::quick() && fs != 48000.0 && v != 1) continue;
            const Chans x = measure::noise(fs, -30.0, 0.25, 7u);
            auto dry = amp_at(v, fs, {{"mix", 0.0f}});
            const long lag = measure::xcorr_lag(x[0], measure::render(*dry, x)[0], 400);
            s.check("mix 0: the input, late by what is reported" + at(v, fs),
                    static_cast<double>(lag - static_cast<long>(dry->latency())), 0.0,
                    lag == static_cast<long>(dry->latency()), "samples", "reported " + std::to_string(dry->latency()));
            // The amplifier's low-passes have a group delay of about 40 us
            // that is its sound and is not reported, hence a bar in time.
            auto wet = amp_at(v, fs, {{"gain", 1.0f}, {"sag", 0.0f}});
            const Chans y = measure::render(*wet, x);
            const long at_lag = measure::xcorr_lag(x[0], y[0], 400);  // whichever way up
            const double off_us = 1e6 * static_cast<double>(at_lag - static_cast<long>(wet->latency())) / fs;
            s.check("the voice against the reported latency" + at(v, fs), off_us, 0.0, std::fabs(off_us) <= 200.0, "us",
                    "within 200 us: the tone stack and the amplifier's band have a delay of their own");
        }
    }
}

void voice_controls(Suite& s) {
    const double fs = 48000.0;
    const Chans tone = measure::sine(fs, 200.0, -12.0, 1.0);
    const Chans notes = chord(fs, -12.0, 0.6);
    double low = 1e9, high = -1e9;
    for (int v = 1; v <= kVoices; ++v) {
        const std::string n = std::string(", ") + kNames[v];
        const auto thd = [&](float gain) {
            auto p = amp_at(v, fs, {{"gain", gain}});
            return measure::thdn_db(measure::render(*p, tone)[0], 12000, fs, 200.0);
        };
        const double clean = thd(1.0f), driven = thd(8.0f);
        s.info("THD+N, 200 Hz at -12 dBFS, Gain 1" + n, clean, "dB");
        s.info("THD+N, 200 Hz at -12 dBFS, Gain 8" + n, driven, "dB");
        // Molten is saturated from the bottom of the knob (voice_spec.cpp).
        const double more = v == static_cast<int>(amp::Voice::Molten) ? 1.0 : 10.0;
        s.check("Gain 1 to 8 adds distortion" + n, driven - clean, more, driven - clean >= more, "dB", "at least");

        const auto gain_at = [&](const char* knob, float to, double f) {
            // Small and clean, so what is measured is the control's response.
            auto p = amp_at(v, fs, {{"gain", 1.0f}, {"master", 2.0f}, {"sag", 0.0f}, {knob, to}});
            return measure::to_db(measure::rms(measure::render(*p, measure::sine(fs, f, -50.0, 0.5))[0], 12000));
        };
        struct Move {
            const char* knob;
            double hz, at_least;
        };
        for (const Move& m : {Move{"bass", 80.0, 6.0}, Move{"middle", 600.0, 3.0}, Move{"treble", 4000.0, 6.0},
                              Move{"presence", 6000.0, 6.0}, Move{"depth", 50.0, 6.0}}) {
            if (measure::quick() && v != static_cast<int>(amp::Voice::Tweed)) break;
            const double d = gain_at(m.knob, 10.0f, m.hz) - gain_at(m.knob, 0.0f, m.hz);
            s.check(std::string(m.knob) + " 0 to 10 at " + std::to_string(static_cast<int>(m.hz)) + " Hz" + n, d,
                    m.at_least, d >= m.at_least, "dB", "at least");
        }
        const double cut = gain_at("tight", 300.0f, 80.0) - gain_at("tight", 20.0f, 80.0);
        s.check_le("Tight 20 to 300 Hz at 80 Hz" + n, cut, -15.0, "dB");

        auto gated = amp_at(v, fs, {{"gate", -40.0f}});
        const double hiss = peak_of(measure::render(*gated, measure::noise(fs, -60.0, 0.5, 5u)));
        s.check_le("Gate at -40 dB: a -60 dBFS hiss, peak out" + n, hiss, 1e-6, "FS");

        auto p = amp_at(v, fs);
        const double level = level_db(*p, fs, notes);
        s.info("a chord at -12 dBFS peak, controls at noon: level" + n, level, "dBFS");
        low = std::min(low, level);
        high = std::max(high, level);

        auto loud = amp_at(v, fs, {{"gain", 10.0f}});
        const Chans y = measure::render(*loud, measure::sine(fs, 4960.0, -12.0, 1.0));
        // The worst case there is: a high note no guitar plays that loud,
        // Gain at the end. The offline prototype gave -44 to -60 dBc.
        s.check_le("aliasing, 4960 Hz at -12 dBFS, Gain 10" + n, measure::alias_dbc(y[0], 12000, fs, 4960.0), -40.0,
                   "dBc");
    }
    s.check_le("loudest voice against the quietest, controls at noon", high - low, 3.0, "dB");
}

void capture_kept(Suite& s) {
    const double fs = 48000.0;
    const std::string file = std::string(SONORA_AMP_TEST_DATA) + "/tiny.nam";
    auto p = amp_at(3, fs);
    std::string err;
    const bool loaded = p->files()->load(0, file, err);
    s.check("a capture loaded while a voice plays: kept, the voice goes on", loaded ? 0.0 : 1.0, 0.0,
            loaded && p->status().voice == amp::Voice::Crown && p->files()->path(0) == file, "", err);
    const Chans x = measure::noise(fs, -12.0, 0.2, 9u);
    auto voice = amp_at(3, fs);
    s.check_le("and the voice is what it was, max |difference|",
               worst(measure::render(*p, x), measure::render(*voice, x)), 0.0, "linear");
    measure::set(*p, "voice", 0.0f);
    p->prepare(fs, 128, 2);
    auto bare = make_amp();
    bare->set_budget(kRelaxed);
    bare->files()->load(0, file, err);
    bare->prepare(fs, 128, 2);
    s.check("back at Capture: the file plays", p->status().builtin ? 1.0 : 0.0, 0.0,
            p->status().loaded && !p->status().builtin && p->status().voice == amp::Voice::Capture, "", p->notice());
    s.check_le("back at Capture: against an amp that only had the file, max |difference|",
               worst(measure::render(*p, x), measure::render(*bare, x)), 0.0, "linear");
}

}  // namespace sonora::native::suites::amp_voices
