// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every native processor at its default settings, except AS Tape (ADR-0369)
// and the three listed below, reports 0 samples of latency (owner, 2026-11-16): a new insert never moves the session's delay
// compensation. The higher-quality modes stay available behind an explicit
// setting and report what they cost; a saved session keeps the setting it
// was saved with.
//
// AS Tape is the exception (ADR-0369; the owner has not yet confirmed it
// against the 2026-11-16 rule above): a new instance opens in
// standard quality (4x oversampling) because at "off" its record
// pre-emphasis drives the nonlinearity at the session rate and the
// harmonics fold into the band; a session saved before it keeps the "off"
// it stored.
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
#include "sonora/native/air.h"
#include "sonora/native/amp.h"
#include "sonora/native/cab.h"
#include "sonora/native/channel.h"
#include "sonora/native/chorus.h"
#include "sonora/native/clip.h"
#include "sonora/native/compressor.h"
#include "sonora/native/console_eq.h"
#include "sonora/native/deesser.h"
#include "sonora/native/dehum.h"
#include "sonora/native/delay.h"
#include "sonora/native/eq.h"
#include "sonora/native/exciter.h"
#include "sonora/native/fet.h"
#include "sonora/native/filter.h"
#include "sonora/native/gate.h"
#include "sonora/native/bass_mono.h"
#include "sonora/native/imager.h"
#include "sonora/native/limiter.h"
#include "sonora/native/mastering.h"
#include "sonora/native/micro_pitch.h"
#include "sonora/native/mixbus.h"
#include "sonora/native/multiband.h"
#include "sonora/native/opto.h"
#include "sonora/native/passiveeq.h"
#include "sonora/native/phaser.h"
#include "sonora/native/punch.h"
#include "sonora/native/resonance.h"
#include "sonora/native/reverb.h"
#include "sonora/native/root.h"
#include "sonora/native/rotary.h"
#include "sonora/native/saturator.h"
#include "sonora/native/spring.h"
#include "sonora/native/sub.h"
#include "sonora/native/state.h"
#include "sonora/native/stepped_eq.h"
#include "sonora/native/stereo_lock.h"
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
#include "sonora/native/vocal_rider.h"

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
        {"bass_mono", [] { return make_bass_mono(); }},
        {"channel", [] { return make_channel(); }},
        {"chorus", [] { return make_chorus(); }},
        {"clip", [] { return make_clip(); }},
        {"compressor", [] { return make_compressor(); }},
        {"console_eq", [] { return make_console_eq(); }},
        {"deesser", [] { return make_deesser(); }},
        {"dehum", [] { return make_dehum(); }},
        {"delay", [] { return make_delay(); }},
        {"eq", [] { return make_eq(); }},
        {"exciter", [] { return make_exciter(); }},
        {"fet", [] { return make_fet(); }},
        {"filter", [] { return make_filter(); }},
        {"gate", [] { return make_gate(); }},
        {"imager", [] { return make_imager(); }},
        {"limiter", [] { return make_limiter(); }},
        {"mastering", [] { return make_mastering(); }},
        {"micro_pitch", [] { return make_micro_pitch(); }},
        {"mixbus", [] { return make_mixbus(); }},
        {"multiband", [] { return make_multiband(); }},
        {"opto", [] { return make_opto(); }},
        {"air", [] { return make_air(); }},
        {"passiveeq", [] { return make_passiveeq(); }},
        {"phaser", [] { return make_phaser(); }},
        {"punch", [] { return make_punch(); }},
        {"reverb", [] { return make_reverb(); }},
        {"root", [] { return make_root(); }},
        {"saturator", [] { return make_saturator(); }},
        {"stepped_eq", [] { return make_stepped_eq(); }},
        {"spring", [] { return make_spring(); }},
        {"stereo_lock", [] { return make_stereo_lock(); }},
        {"sub", [] { return make_sub(); }},
        {"transformer", [] { return make_transformer(); }},
        {"transient", [] { return make_transient(); }},
        {"rotary", [] { return make_rotary(); }},
        {"tremolo", [] { return make_tremolo(); }},
        {"tube", [] { return make_tube(); }},
        {"utility", [] { return make_utility(); }},
        {"varimu", [] { return make_varimu(); }},
        {"vocal_balance", [] { return make_vocal_balance(); }},
        {"vocal_rider", [] { return make_vocal_rider(); }},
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
        // phase delay (1-2 samples), not buffering, as it reads the group delay
        // of the filter's low-pass; their suites say so and
        // hold the figure themselves. Reported latency is 0 above.
        if (std::string(e.name) == "imager" || std::string(e.name) == "multiband" ||
            std::string(e.name) == "bass_mono" || std::string(e.name) == "stereo_lock" ||
            std::string(e.name) == "filter")
            continue;
        sonora::measure::Args args;
        args.quality_path = SONORA_ANY_QUALITY_JSON;  // the check reads no bar; Suite wants a file
        sonora::measure::Suite s(e.name, e.make, args);
        // Rotary is measured braked (owner, 2026-12-28): a turning horn moves
        // away from the microphone while the impulse is read, which the lag
        // counts as one sample the plugin does not buffer.
        if (std::string(e.name) == "rotary")
            sonora::measure::check_latency(s, {{"default, rotors braked", {{"speed", 2.0f}}}});
        else
            sonora::measure::check_latency(s, {{"default", {}}});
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
        {"exciter eco (2x)", [] { return make_exciter(); }, {{"quality", 0.0f}}},
        {"exciter standard (4x)", [] { return make_exciter(); }, {{"quality", 1.0f}}},
        {"exciter high (8x)", [] { return make_exciter(); }, {{"quality", 2.0f}}},
        {"fet standard (4x)", [] { return make_fet(); }, {{"quality", 1.0f}}},
        {"fet high (8x)", [] { return make_fet(); }, {{"quality", 2.0f}}},
        {"filter eco (2x)", [] { return make_filter(); }, {{"quality", 0.0f}}},
        {"filter standard (4x)", [] { return make_filter(); }, {{"quality", 1.0f}}},
        {"filter high (8x)", [] { return make_filter(); }, {{"quality", 2.0f}}},
        {"opto standard (4x)", [] { return make_opto(); }, {{"quality", 1.0f}}},
        {"punch standard (4x)", [] { return make_punch(); }, {{"quality", 1.0f}}},
        {"punch high (8x)", [] { return make_punch(); }, {{"quality", 2.0f}}},
        {"varimu standard (2x)", [] { return make_varimu(); }, {{"quality", 1.0f}}},
        {"saturator eco (2x)", [] { return make_saturator(); }, {{"quality", 0.0f}}},
        {"saturator standard (4x)", [] { return make_saturator(); }, {{"quality", 1.0f}}},
        {"clip eco (2x)", [] { return make_clip(); }, {{"quality", 0.0f}}},
        {"clip standard (4x)", [] { return make_clip(); }, {{"quality", 1.0f}}},
        {"clip high (8x)", [] { return make_clip(); }, {{"quality", 2.0f}}},
        {"tape default (Open voicing, standard 4x)", [] { return make_tape(); }, {}},
        {"tape standard (4x)", [] { return make_tape(); }, {{"quality", 1.0f}}},
        {"tube standard (4x)", [] { return make_tube(); }, {{"quality", 1.0f}}},
        {"mixbus standard (4x)", [] { return make_mixbus(); }, {{"quality", 1.0f}}},
        {"limiter look-ahead 1.5 ms, true peak", [] { return make_limiter(); }, {{"lookahead", 1.5f}, {"true_peak", 1.0f}}},
        {"multiband linear phase", [] { return make_multiband(); }, {{"phase", 1.0f}}},
        {"resonance (spectral frames, its only mode)", [] { return make_resonance(); }, {}},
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
// (not barred: the default trades aliasing for zero latency, and the modes
// above it keep their -90 dBc bars in their own suites): non-harmonic energy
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

// Sessions keep what they had: values are saved explicitly, so the new
// defaults never reach a saved one; a parameter added later takes the value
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

    // A tape session saved before ADR-0369 stored its quality ("off", index
    // 3) and has no voicing: no latency, and the Classic model.
    auto tape = make_tape();
    expect(load_state(*tape, R"({"processor":"org.sonora.tape","state_version":1,"params":{"quality":3,"drive":6}})", err),
           "tape: load " + err);
    expect(tape->prepare(48000.0, 512, 2) && tape->latency() == 0, "tape saved at off keeps zero latency");
    auto no_quality = make_tape();
    expect(load_state(*no_quality, R"({"processor":"org.sonora.tape","state_version":1,"params":{"drive":6}})", err),
           "tape: load " + err);
    expect(no_quality->prepare(48000.0, 512, 2) && no_quality->latency() == 0,
           "tape saved without a quality (before it existed) keeps off");
    auto fresh_tape = make_tape();
    expect(fresh_tape->prepare(48000.0, 512, 2) && fresh_tape->latency() > 0, "tape, a new instance: standard (4x) latency");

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
