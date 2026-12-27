// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plugin's amp (amp.h, make_amp_plugin): the audit of 2026-12-27 found
// AS Amp's output equal to its input as installed (null -222 dB), because no
// capture was shipped and none was loaded. Held here: with nothing in the
// slot the built-in capture plays, at every rate; silence in is silence out
// (the network alone idles at -58.6 dBFS of DC); a session's own file still
// plays, sample for sample as before; and the class E refusal is still said.
#include "suite_builtin.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>

#include "sonora/dsp/resample.h"
#include "sonora/native/amp.h"

namespace sonora::native::suites::amp_builtin {

namespace {

using measure::Chans;
using measure::Suite;

constexpr amp::Budget kRelaxed = {1.0e6, 2.0e6};
constexpr amp::Budget kImpossible = {1.0, 2.0};

void ok(Suite& s, const std::string& what, bool pass, const std::string& note = {}) {
    s.check(what, pass ? 0.0 : 1.0, 0.0, pass, "", note);
}

std::string data(const char* file) { return std::string(SONORA_AMP_TEST_DATA) + "/" + file; }

std::unique_ptr<Amp> plugin_amp() {
    auto p = make_amp_plugin();
    p->set_budget(kRelaxed);
    return p;
}

// rms(y - x delayed by lag) over rms(x), in dB, after `from`.
double difference_db(const Chans& x, const Chans& y, std::size_t lag, std::size_t from) {
    double d = 0.0, r = 0.0;
    for (std::size_t n = std::max(from, lag); n < y[0].size(); ++n) {
        const double e = static_cast<double>(y[0][n]) - x[0][n - lag];
        d += e * e;
        r += static_cast<double>(x[0][n - lag]) * x[0][n - lag];
    }
    return r > 0.0 && d > 0.0 ? 10.0 * std::log10(d / r) : -400.0;
}

double peak_of(const Chans& y) {
    double m = 0.0;
    for (const auto& c : y) m = std::max(m, measure::peak(c));
    return m;
}

double worst_difference(const Chans& a, const Chans& b) {
    double m = 0.0;
    for (std::size_t c = 0; c < a.size() && c < b.size(); ++c)
        for (std::size_t n = 0; n < a[c].size() && n < b[c].size(); ++n)
            m = std::max(m, static_cast<double>(std::fabs(a[c][n] - b[c][n])));
    return m;
}

}  // namespace

void plays_by_default(Suite& s) {
    {
        std::ifstream f(SONORA_AMP_BUILTIN_CAPTURE, std::ios::binary);
        const std::string file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        ok(s, "built-in capture: the compiled-in bytes are the manifest's file",
           !file.empty() && amp::default_capture_bytes() == std::string_view(file),
           std::to_string(amp::default_capture_bytes().size()) + " bytes");
    }
    for (double fs : measure::kRates) {
        const std::string at = ", " + std::to_string(static_cast<int>(fs)) + " Hz";
        auto p = plugin_amp();
        p->prepare(fs, 128, 2);
        const amp::Status st = p->status();
        ok(s, "nothing loaded: the built-in capture plays" + at, st.loaded && st.builtin && p->notice().empty(),
           p->notice());
        dsp::RatePlan plan;
        std::string err;
        const std::uint32_t want = dsp::plan_rates(fs, 48000.0, &plan, &err) ? plan.latency : 0;
        s.check("nothing loaded: latency is the built-in 48 kHz capture's" + at, p->latency(), want,
                p->latency() == want, "samples");
        // As installed the difference from the input was -222 dB. 1 kHz at
        // -6 dBFS, where the capture's own network, run apart from this code,
        // gives -8.5 dB; at -12 dBFS the stage is nearly clean (-21.9 dB).
        const Chans x = measure::sine(fs, 1000.0, -6.0, 0.5);
        const Chans y = measure::render(*p, x);
        const double d = difference_db(x, y, p->latency(), static_cast<std::size_t>(0.25 * fs));
        s.check("nothing loaded: the output is not the input, rms(out - in) / rms(in)" + at, d, -20.0, d >= -20.0,
                "dB", "at least -20 dB");
        p->reset();
        const double quiet = peak_of(measure::render(*p, measure::silence(fs, 0.5)));
        s.check_le("nothing loaded: silence in, peak out" + at, quiet, 1e-6, "FS",
                   "the network's idle output (" + std::to_string(st.idle) + ") is taken off");
    }
    // The input gain reaches the network: +12 dB in is not the same sound.
    const double fs = 48000.0;
    const Chans x = measure::sine(fs, 1000.0, -12.0, 0.5);
    auto a = plugin_amp();
    auto b = plugin_amp();
    measure::set(*b, "input", 12.0f);
    a->prepare(fs, 128, 2);
    b->prepare(fs, 128, 2);
    const Chans ya = measure::render(*a, x), yb = measure::render(*b, x);
    const std::size_t from = static_cast<std::size_t>(0.25 * fs);
    const double gain = measure::to_db(measure::rms(yb[0], from)) - measure::to_db(measure::rms(ya[0], from));
    s.check("nothing loaded: input +12 dB changes the output level by", gain, 1.0, std::fabs(gain) >= 1.0, "dB",
            "at least 1 dB");
    // An amp with nothing built in is still the input (Tone Match and AS
    // Neural Tube own one and load their own network).
    auto bare = make_amp();
    bare->prepare(fs, 128, 2);
    ok(s, "make_amp(): nothing built in, nothing loaded", !bare->status().loaded && !bare->status().builtin);
}

void a_file_replaces_it(Suite& s) {
    const double fs = 48000.0;
    Chans x = measure::noise(fs, -12.0, 0.25, 21u);
    x[1] = x[0];  // the amp sums to mono
    // A state that names a file, restored before the plugin starts: that
    // file plays, and exactly as in an amp with nothing built in.
    auto p = plugin_amp();
    auto bare = make_amp();
    bare->set_budget(kRelaxed);
    std::string err;
    const bool loaded = p->files()->load(0, data("lstm_1x16.nam"), err);
    bare->files()->load(0, data("lstm_1x16.nam"), err);
    p->prepare(fs, 128, 2);
    bare->prepare(fs, 128, 2);
    const amp::Status st = p->status();
    ok(s, "a file in the slot: it plays, not the built-in capture",
       loaded && st.loaded && !st.builtin && p->files()->path(0) == data("lstm_1x16.nam"), err);
    const Chans y = measure::render(*p, x);
    const double same = worst_difference(y, measure::render(*bare, x));
    s.check("a file in the slot: against an amp with nothing built in, max |difference|", same, 0.0, same == 0.0,
            "linear", "a session with its own capture sounds as it did");

    // Cleared while running: the built-in capture is handed over.
    err.clear();
    const bool cleared = p->files()->load(0, "", err);
    measure::render(*p, measure::silence(fs, 0.1));  // the audio thread takes it over
    const amp::Status back = p->status();
    ok(s, "an empty path: the built-in capture plays again",
       cleared && back.loaded && back.builtin && p->files()->path(0).empty(), err);
    const double quiet = peak_of(measure::render(*p, measure::silence(fs, 0.25)));
    s.check_le("an empty path: silence in, peak out once it is taken over", quiet, 1e-6, "FS");

    // And a file chosen while the built-in one plays replaces it.
    err.clear();
    const bool chosen = p->files()->load(0, data("tiny.nam"), err);
    measure::render(*p, measure::silence(fs, 0.1));
    ok(s, "a file chosen while running: it plays, not the built-in capture",
       chosen && p->status().loaded && !p->status().builtin, err);
}

void refused_and_tried_again(Suite& s) {
    const double fs = 48000.0;
    auto p = make_amp_plugin();
    p->set_budget(kImpossible);
    p->prepare(fs, 128, 2);
    const std::string notice = p->notice();
    ok(s, "built-in capture over budget: not loaded, the notice names the figure and class E",
       !p->status().loaded && notice.find("class E") != std::string::npos, notice);
    const Chans x = measure::noise(fs, -6.0, 0.25, 9u);
    const Chans y = measure::render(*p, x);
    const double e = worst_difference(x, y);
    s.check("built-in capture over budget: the input passes, max |difference|", e, 0.0, e == 0.0, "linear");
    p->set_budget(kRelaxed);
    p->prepare(fs, 128, 2);
    ok(s, "built-in capture: the next prepare() loads it and the notice is gone",
       p->status().loaded && p->status().builtin && p->notice().empty(), p->notice());
}

}  // namespace sonora::native::suites::amp_builtin
