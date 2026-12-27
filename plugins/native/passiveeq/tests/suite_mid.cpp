// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Tube EQ as two racks (ADR-0390): every frequency selector moves the
// response while audio runs, without a click; the mid sections against their
// analog prototypes at every step; the rack out of circuit or flat is not
// there at all, bit for bit; an old state opens flat.
#include "mid_checks.h"

#include <cmath>
#include <complex>
#include <memory>
#include <string>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/native/passiveeq.h"
#include "sonora/native/state.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

std::unique_ptr<Processor> ready(const Suite& s, double fs, const Config& c) {
    auto p = s.make();
    measure::apply(*p, c);
    p->prepare(fs, 128, 2);
    return p;
}

std::string rate_text(double fs) { return ", " + std::to_string(static_cast<int>(fs)) + " Hz"; }

double max_difference(const Chans& a, const Chans& b, std::size_t from) {
    double worst = 0.0;
    for (std::size_t c = 0; c < a.size(); ++c)
        for (std::size_t i = from; i < a[c].size(); ++i)
            worst = std::fmax(worst, std::fabs(static_cast<double>(a[c][i]) - b[c][i]));
    return worst;
}

// A selector turned at half a second, against an instance that stood there
// from the start.
void selectors_live(Suite& s) {
    struct Move {
        const char* id;
        float to;
        const char* knob;
        float knob_db;
        double tone_hz;  // where the two positions differ most
    };
    const Move moves[] = {
        {"lf_freq", 3.0f, "lf_boost", 14.0f, 60.0},      {"hf_freq", 6.0f, "hf_boost", 16.0f, 12000.0},
        {"hf_atten_freq", 2.0f, "hf_atten", 20.0f, 8000.0}, {"mid_lo_freq", 4.0f, "mid_lo_boost", 10.0f, 1000.0},
        {"mid_dip_freq", 10.0f, "mid_dip", 10.0f, 7000.0},  {"mid_hi_freq", 4.0f, "mid_hi_boost", 10.0f, 5000.0},
    };
    const double fs = 48000.0;
    const auto at = static_cast<std::uint64_t>(0.5 * fs);
    // The smoothing's 20 ms, and the time a 20 Hz shelf takes to settle.
    const auto settled = static_cast<std::size_t>(0.9 * fs);
    for (const Move& m : moves) {
        const Config cfg = {{m.knob, m.knob_db}};
        const Chans x = measure::sine(fs, m.tone_hz, -30.0, 1.4);
        auto turned = ready(s, fs, cfg);
        const Chans a = measure::render(*turned, x, {{at, measure::param_index(*turned, m.id), m.to}});
        Config there = cfg;
        there.push_back({m.id, m.to});
        auto stood = ready(s, fs, there);
        const Chans b = measure::render(*stood, x);
        const auto db = [&](const Chans& y, std::size_t from, std::size_t to) {
            return measure::to_db(measure::rms(y[0], from, to));
        };
        const std::string what = std::string("'") + m.id + "' turned while audio runs: ";
        s.check_le(what + "distance from the new position", std::fabs(db(a, settled, x[0].size()) - db(b, settled, x[0].size())),
                   s.bar("selector.settled_db"), "dB");
        const double moved = std::fabs(db(a, settled, x[0].size()) - db(a, at - 9600, at));
        s.check(what + "distance from the old one, at least", moved, s.bar("selector.moved_db"),
                moved >= s.bar("selector.moved_db"), "dB");

        const Chans low = measure::zipper_tone(fs, 1.0);
        auto clicks = ready(s, fs, cfg);
        const Chans y = measure::render(*clicks, low, {{at, measure::param_index(*clicks, m.id), m.to}});
        s.check_le(what + "HF residue peak", measure::to_db(measure::hf_residue_peak(y[0], fs, at - 4800)),
                   s.bar("zipper_dbfs"), "dBFS");
    }
}

void against_prototypes(Suite& s) {
    using namespace passiveeq;
    struct Section {
        const char* knob;
        const char* selector;
        const double* hz;
        int steps;
        double q, sign;
    };
    const Section sections[] = {{"mid_lo_boost", "mid_lo_freq", kMidLoFreqs, 5, kMidPeakQ, 1.0},
                                {"mid_dip", "mid_dip_freq", kMidDipFreqs, 11, kMidDipQ, -1.0},
                                {"mid_hi_boost", "mid_hi_freq", kMidHiFreqs, 5, kMidPeakQ, 1.0}};
    for (double fs : measure::kRates) {
        Chans impulse = measure::silence(fs, 0.5);
        for (auto& ch : impulse) ch[0] = 0.5f;
        for (const Section& sec : sections) {
            double worst = 0.0;
            for (int step = 0; step < sec.steps; ++step) {
                auto p = ready(s, fs, {{sec.knob, 10.0f}, {sec.selector, static_cast<float>(step)}});
                const Chans ir = measure::render(*p, impulse);
                const dsp::FilterSpec spec{dsp::Shape::Peak, sec.hz[step], sec.q, sec.sign * 10.0};
                for (double f = 40.0; f <= fs / 3.0; f *= 1.25) {
                    const double got = measure::response_db_deg(ir[0], f, fs).first - measure::to_db(0.5);
                    worst = std::fmax(worst, std::fabs(got - measure::to_db(std::abs(dsp::analog_response(spec, f)))));
                }
            }
            s.check_le(std::string("'") + sec.knob + "' at 10 dB, every frequency step: distance from the prototype" +
                           rate_text(fs),
                       worst, s.bar("response.magnitude_db"), "dB");
        }
    }
}

const Config kMidUp = {{"mid_lo_boost", 8.0f}, {"mid_lo_freq", 0.0f}, {"mid_dip", 6.0f},
                       {"mid_dip_freq", 3.0f}, {"mid_hi_boost", 7.0f}, {"mid_hi_freq", 2.0f}};

void out_of_circuit(Suite& s) {
    const double fs = 48000.0;
    const Chans x = measure::noise(fs, -12.0, 1.0, 5);
    const Config program = {{"lf_boost", 6.0f}, {"lf_atten", 4.0f}, {"hf_boost", 5.0f}};
    auto plain = ready(s, fs, program);
    const Chans want = measure::render(*plain, x);
    Config out = program;
    out.insert(out.end(), kMidUp.begin(), kMidUp.end());
    out.push_back({"mid_in", 0.0f});
    auto off = ready(s, fs, out);
    s.check_le("mid rack out, its knobs up: max |difference| from the program rack alone",
               max_difference(measure::render(*off, x), want, 0), 0.0, "FS");
    // Taken out while audio runs: once faded, the sections are not run.
    out.back().second = 1.0f;
    auto live = ready(s, fs, out);
    const Chans y = measure::render(*live, x, {{9600, measure::param_index(*live, "mid_in"), 0.0f}});
    s.check("mid rack in: it is heard", max_difference(y, want, 0), 0.01, max_difference(y, want, 0) > 0.01, "FS");
    s.check_le("mid rack taken out while audio runs: max |difference| 0.1 s later", max_difference(y, want, 14400), 0.0,
               "FS");
}

void old_state(Suite& s) {
    auto p = s.make();
    measure::apply(*p, kMidUp);
    std::string error;
    const bool loaded = load_state(
        *p, R"({"processor":"org.sonora.passiveeq","state_version":1,"params":{"lf_boost":6,"lf_freq":2}})", error);
    bool flat = loaded && p->param(passiveeq::kLfFreq) == 2.0f;
    for (std::uint32_t k : {passiveeq::kMidLoBoost, passiveeq::kMidDip, passiveeq::kMidHiBoost})
        flat = flat && p->param(k) == 0.0f && p->descriptor().params[k].def == 0.0f;
    s.check("a version 1 state loads with the mid rack flat", flat ? 1.0 : 0.0, 1.0, flat, "", error);
}

}  // namespace

void passiveeq_mid_checks(Suite& s) {
    selectors_live(s);
    against_prototypes(s);
    out_of_circuit(s);
    old_state(s);
    measure::check_zipper_at(s, kMidUp, " (mid rack up)", -6.0, {"mid_in", "mid_lo_boost", "mid_dip", "mid_hi_boost"});
    Config all = kMidUp;
    for (const auto& kv : Config{{"lf_boost", 6.0f}, {"lf_atten", 3.0f}, {"hf_boost", 5.0f}, {"hf_atten", 2.0f},
                                 {"iron", 1.0f}, {"drive", 6.0f}})
        all.push_back(kv);
    measure::check_nonfinite(s, all);
    measure::check_reset(s, all);
    measure::check_cpu(s, all, " (both racks, iron)");
}

}  // namespace sonora::native::suites
