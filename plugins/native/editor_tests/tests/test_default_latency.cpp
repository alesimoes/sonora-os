// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every native processor at its default settings reports 0 samples of
// latency (owner, 2026-11-16): a new insert never moves the session's delay
// compensation. The higher-quality modes stay available behind an explicit
// setting and report what they cost; a saved session keeps the setting it
// was saved with.
//
// The four colour processors (tube, saturator, tape, mix bus) are the
// exception (ADR-0011 Amendment 5): they open at 4x and report the
// oversampler's latency, held here to the Amendment's figures. What a state
// saved before that loads as is native_colour_quality_compat's.
//
// Three processors cannot be zero, and the test says so instead of skipping
// them: the tuner (a pitch shifter's grain reach is its latency), the amp
// (a capture at another rate than the session's goes through a resampler;
// with nothing loaded at 48 kHz it is zero) and Tonal Trim (a linear-phase
// FIR: half its length plus the hop of its fixed grid, ADR-0333).
//
// The measured-equals-reported check is the harness's (measure::check_latency),
// run here on the default of every zero-latency processor, so "0" is what the
// audio does and not only what is declared.
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "sonora/measure/measure.h"
#include "sonora/native/amp.h"
#include "sonora/native/cab.h"
#include "sonora/native/chorus.h"
#include "sonora/native/compressor.h"
#include "sonora/native/deesser.h"
#include "sonora/native/delay.h"
#include "sonora/native/eq.h"
#include "sonora/native/fet.h"
#include "sonora/native/gate.h"
#include "sonora/native/imager.h"
#include "sonora/native/limiter.h"
#include "sonora/native/mastering.h"
#include "sonora/native/mixbus.h"
#include "sonora/native/multiband.h"
#include "sonora/native/opto.h"
#include "sonora/native/passiveeq.h"
#include "sonora/native/phaser.h"
#include "sonora/native/reverb.h"
#include "sonora/native/saturator.h"
#include "sonora/native/state.h"
#include "sonora/native/tape.h"
#include "sonora/native/tonaltrim.h"
#include "sonora/native/transformer.h"
#include "sonora/native/transient.h"
#include "sonora/native/tremolo.h"
#include "sonora/native/tube.h"
#include "sonora/native/tuner.h"
#include "sonora/native/utility.h"
#include "sonora/native/varimu.h"
#include "sonora/native/vocal_balance.h"

namespace {

using namespace sonora::native;
using Make = std::function<std::unique_ptr<Processor>()>;

int failed = 0;

void expect(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL %s\n", what.c_str());
        ++failed;
    }
}

const double kRates[] = {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0};

struct Entry {
    const char* name;
    Make make;
};

std::vector<Entry> zero_latency_processors() {
    return {
        {"chorus", [] { return make_chorus(); }},
        {"compressor", [] { return make_compressor(); }},
        {"deesser", [] { return make_deesser(); }},
        {"delay", [] { return make_delay(); }},
        {"eq", [] { return make_eq(); }},
        {"fet", [] { return make_fet(); }},
        {"gate", [] { return make_gate(); }},
        {"imager", [] { return make_imager(); }},
        {"limiter", [] { return make_limiter(); }},
        {"mastering", [] { return make_mastering(); }},
        {"multiband", [] { return make_multiband(); }},
        {"opto", [] { return make_opto(); }},
        {"passiveeq", [] { return make_passiveeq(); }},
        {"phaser", [] { return make_phaser(); }},
        {"reverb", [] { return make_reverb(); }},
        {"transformer", [] { return make_transformer(); }},
        {"transient", [] { return make_transient(); }},
        {"tremolo", [] { return make_tremolo(); }},
        {"utility", [] { return make_utility(); }},
        {"varimu", [] { return make_varimu(); }},
        {"vocal_balance", [] { return make_vocal_balance(); }},
        {"cab", [] { return make_cab(); }},
    };
}

void defaults_report_zero() {
    for (const Entry& e : zero_latency_processors()) {
        for (double fs : kRates) {
            for (std::uint32_t ch : {1u, 2u}) {
                auto p = e.make();
                if (!p->prepare(fs, 512, ch)) continue;  // a layout it does not support
                expect(p->latency() == 0, std::string(e.name) + " at default, " + std::to_string(static_cast<int>(fs)) +
                                              " Hz, " + std::to_string(ch) + " ch: latency " +
                                              std::to_string(p->latency()) + ", want 0");
            }
        }
    }
}

// What the audio does, not only what is declared: measured latency equals
// the reported 0 at every rate, and bypass is the input.
void defaults_measure_zero() {
    for (const Entry& e : zero_latency_processors()) {
        // Crossover all-pass banks: the cross-correlation lag reads their
        // phase delay (1-2 samples), not buffering; their suites say so and
        // hold the figure themselves. Reported latency is 0 above.
        if (std::string(e.name) == "imager" || std::string(e.name) == "multiband") continue;
        sonora::measure::Args args;
        args.quality_path = SONORA_ANY_QUALITY_JSON;  // the check reads no bar; Suite wants a file
        sonora::measure::Suite s(e.name, e.make, args);
        sonora::measure::check_latency(s, {{"default", {}}});
        expect(s.finish() == 0, std::string(e.name) + ": measured latency differs from reported at default");
    }
}

// The colour processors' default: 4x, its latency reported exactly at every
// rate and measured equal to it. 45 samples at 48 kHz and 76 at 44.1 kHz are
// the Amendment's figures.
void colour_defaults_report_4x() {
    const std::vector<Entry> colour = {
        {"tube", [] { return make_tube(); }},
        {"saturator", [] { return make_saturator(); }},
        {"tape", [] { return make_tape(); }},
        {"mixbus", [] { return make_mixbus(); }},
    };
    for (const Entry& e : colour) {
        for (double fs : kRates) {
            for (std::uint32_t ch : {1u, 2u}) {
                auto fresh = e.make();
                auto standard = e.make();
                for (std::uint32_t i = 0; i < standard->descriptor().param_count; ++i) {
                    if (std::string(standard->descriptor().params[i].id) == "quality") standard->set_param(i, 1.0f);
                }
                expect(fresh->prepare(fs, 512, ch) && standard->prepare(fs, 512, ch), std::string(e.name) + ": prepare");
                const std::uint32_t lat = fresh->latency();
                if (ch == 2) std::printf("colour default (4x), %s, %.0f Hz: latency %u samples\n", e.name, fs, lat);
                const std::string at = std::string(e.name) + " at default, " + std::to_string(static_cast<int>(fs)) + " Hz";
                expect(lat > 0 && lat == standard->latency(), at + ": latency is not standard (4x)'s");
                if (fs == 48000.0) expect(lat == 45, at + ": latency " + std::to_string(lat) + ", Amendment 5 says 45");
                if (fs == 44100.0) expect(lat == 76, at + ": latency " + std::to_string(lat) + ", Amendment 5 says 76");
            }
        }
        sonora::measure::Args args;
        args.quality_path = SONORA_ANY_QUALITY_JSON;
        sonora::measure::Suite s(e.name, e.make, args);
        // Tape at 30 in/s with the bump off, as its own suite measures it: the
        // head's low-frequency group delay is shaping, not latency.
        sonora::measure::Config c;
        if (std::string(e.name) == "tape") c = {{"speed", 2.0f}, {"bump", 0.0f}};
        sonora::measure::check_latency(s, {{"default (4x)", c}});
        expect(s.finish() == 0, std::string(e.name) + ": measured latency differs from reported at default");
    }
}

// The explicit higher-quality modes are still there and report their cost.
struct Mode {
    const char* what;
    Make make;
    std::vector<std::pair<const char*, float>> set;
};

void explicit_modes_report_latency() {
    const std::vector<Mode> modes = {
        {"eq analog matched (2x)", [] { return make_eq(); }, {{"mode", 1.0f}}},
        {"fet standard (4x)", [] { return make_fet(); }, {{"quality", 1.0f}}},
        {"fet high (8x)", [] { return make_fet(); }, {{"quality", 2.0f}}},
        {"opto standard (4x)", [] { return make_opto(); }, {{"quality", 1.0f}}},
        {"varimu standard (2x)", [] { return make_varimu(); }, {{"quality", 1.0f}}},
        {"saturator eco (2x)", [] { return make_saturator(); }, {{"quality", 0.0f}}},
        {"saturator standard (4x)", [] { return make_saturator(); }, {{"quality", 1.0f}}},
        {"tape standard (4x)", [] { return make_tape(); }, {{"quality", 1.0f}}},
        {"tube standard (4x)", [] { return make_tube(); }, {{"quality", 1.0f}}},
        {"mixbus standard (4x)", [] { return make_mixbus(); }, {{"quality", 1.0f}}},
        {"limiter look-ahead 1.5 ms, true peak", [] { return make_limiter(); }, {{"lookahead", 1.5f}, {"true_peak", 1.0f}}},
        {"multiband linear phase", [] { return make_multiband(); }, {{"phase", 1.0f}}},
        {"mastering true-peak look-ahead", [] { return make_mastering(); }, {{"latency", 1.0f}}},
    };
    for (const Mode& m : modes) {
        for (double fs : {44100.0, 48000.0, 96000.0}) {
            auto p = m.make();
            for (const auto& kv : m.set) {
                bool found = false;
                for (std::uint32_t i = 0; i < p->descriptor().param_count; ++i) {
                    if (std::string(p->descriptor().params[i].id) == kv.first) {
                        p->set_param(i, kv.second);
                        found = true;
                    }
                }
                expect(found, std::string(m.what) + ": no parameter " + kv.first);
            }
            expect(p->prepare(fs, 512, 2), std::string(m.what) + ": prepare");
            std::printf("explicit mode, %s, %.0f Hz: latency %u samples\n", m.what, fs, p->latency());
            expect(p->latency() > 0, std::string(m.what) + " at " + std::to_string(static_cast<int>(fs)) +
                                         " Hz reports 0, want its latency");
        }
    }
}

// The price of "off" on the four oversampled colour processors, reported
// (not barred; the default's bars are native_valve_harness's): non-harmonic energy
// of a hot 9 kHz tone at 48 kHz, each quality, in dBc.
void report_off_aliasing() {
    struct Row {
        const char* name;
        Make make;
        std::vector<std::pair<const char*, float>> hot;
    };
    const std::vector<Row> rows = {
        {"saturator", [] { return make_saturator(); }, {{"drive", 24.0f}, {"shape", 2.0f}}},
        {"tape", [] { return make_tape(); }, {{"drive", 18.0f}, {"bump", 0.0f}}},
        {"tube", [] { return make_tube(); }, {{"drive", 24.0f}}},
        {"mixbus", [] { return make_mixbus(); }, {{"threshold", 0.0f}, {"knee", 0.0f}, {"colour", 100.0f}}},
    };
    const double fs = 48000.0;
    const char* const names[] = {"eco (2x)", "standard (4x)", "high (8x)", "off"};
    for (const Row& r : rows) {
        for (int q = 0; q < 4; ++q) {
            auto p = r.make();
            for (const auto& kv : r.hot) {
                for (std::uint32_t i = 0; i < p->descriptor().param_count; ++i) {
                    if (std::string(p->descriptor().params[i].id) == kv.first) p->set_param(i, kv.second);
                }
            }
            for (std::uint32_t i = 0; i < p->descriptor().param_count; ++i) {
                if (std::string(p->descriptor().params[i].id) == "quality") p->set_param(i, static_cast<float>(q));
            }
            if (!p->prepare(fs, 128, 1)) continue;
            const auto y = sonora::measure::render(*p, sonora::measure::sine(fs, 9000.0, -6.0, 1.5, 1));
            std::printf("aliasing, %s, %s: %.1f dBc (latency %u)\n", r.name, names[q],
                        sonora::measure::alias_dbc(y[0], static_cast<std::size_t>(0.6 * fs), fs, 9000.0), p->latency());
        }
    }
}

// The three that cannot be zero: reported, and marked here.
void inherent_latency() {
    for (double fs : kRates) {
        auto t = make_tuner();
        expect(t->prepare(fs, 512, 1) && t->latency() > 0, "tuner: pitch shifting needs its grain reach");
        auto a = make_amp();
        expect(a->prepare(fs, 512, 1), "amp: prepare");
        std::printf("amp, nothing loaded, %.0f Hz: latency %u (the resampler to a 48 kHz capture)\n", fs, a->latency());
        if (fs == 48000.0) expect(a->latency() == 0, "amp at 48 kHz: no rate conversion, no latency");
        auto tt = make_tonaltrim();
        expect(tt->prepare(fs, 512, 2), "tonaltrim: prepare");
        std::printf("tonaltrim, %.0f Hz: latency %u (hop + half the 256-tap FIR)\n", fs, tt->latency());
        if (fs == 48000.0) expect(tt->latency() == 256, "tonaltrim at 48 kHz: 128 + 128 samples");
        else expect(tt->latency() > 0, "tonaltrim: a linear-phase FIR has latency at every rate");
    }
}

// Sessions keep what they had: a state's explicit values are never
// overridden by a new default; a parameter added later takes the value
// the old session ran with (ParamInfo::absent_value).
void saved_sessions_keep_their_settings() {
    std::string err;
    auto fet = make_fet();
    expect(load_state(*fet, R"({"processor":"org.sonora.fet","state_version":1,"params":{"quality":1}})", err),
           "fet: load " + err);
    expect(fet->prepare(48000.0, 512, 2) && fet->latency() > 0, "fet saved at standard (4x) keeps its latency");

    auto sat = make_saturator();
    expect(load_state(*sat, R"({"processor":"org.sonora.saturator","state_version":1,"params":{"quality":0}})", err),
           "saturator: load " + err);
    expect(sat->prepare(48000.0, 512, 2) && sat->latency() > 0, "saturator saved at eco (2x) keeps index 0");

    // Saved before the Latency choice existed: it ran the true-peak chain.
    auto old = make_mastering();
    expect(load_state(*old, R"({"processor":"org.sonora.mastering","state_version":1,"params":{"gain":-3}})", err),
           "mastering: load " + err);
    expect(old->prepare(48000.0, 512, 2) && old->latency() > 0,
           "mastering saved before the Latency choice keeps its true-peak chain");
    auto fresh = make_mastering();
    expect(fresh->prepare(48000.0, 512, 2) && fresh->latency() == 0, "mastering, a new instance: zero latency");
}

}  // namespace

int main() {
    defaults_report_zero();
    defaults_measure_zero();
    colour_defaults_report_4x();
    explicit_modes_report_latency();
    inherent_latency();
    report_off_aliasing();
    saved_sessions_keep_their_settings();
    if (failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failed);
        return 1;
    }
    std::printf("native default latency: all passed\n");
    return 0;
}
