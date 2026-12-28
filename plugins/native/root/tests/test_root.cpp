// SPDX-License-Identifier: GPL-3.0-or-later
//
// What AS Root does to a sound (ADR-0413 section 7). The bars are arithmetic
// on the design, not measurements of it.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <utility>
#include <vector>

#include "sonora/measure/measure.h"
#include "sonora/native/root.h"

namespace {
thread_local bool t_counting = false;
std::atomic<long> g_allocations{0};
}  // namespace

void* operator new(std::size_t n) {
    if (t_counting) g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace sonora;
using measure::Chans;
using Settings = std::vector<std::pair<const char*, float>>;

constexpr double kFs = 48000.0;
constexpr double kPi = 3.14159265358979323846;
constexpr double kC2 = 65.4064, kE2 = 82.4069, kG2 = 97.9989, kA2 = 110.0;

int failed = 0;

void expect(bool ok, const char* what, double got = 0.0) {
    if (ok) return;
    std::fprintf(stderr, "FAIL %s (got %g)\n", what, got);
    ++failed;
}

std::size_t at(double seconds) { return static_cast<std::size_t>(seconds * kFs); }

std::unique_ptr<native::Processor> make(const Settings& s, std::uint32_t channels = 2) {
    auto p = native::make_root();
    for (const auto& [id, v] : s) measure::set(*p, id, v);
    expect(p->prepare(kFs, 512, channels), "prepare");
    return p;
}

Chans run(const Settings& s, const Chans& in, const std::vector<measure::Event>& events = {},
          const measure::RenderOptions& opt = {}) {
    auto p = make(s, static_cast<std::uint32_t>(in.size()));
    return measure::render(*p, in, events, opt);
}

measure::Event note_at(double seconds, double hz) {
    return {at(seconds), native::root::kNote, static_cast<float>(hz)};
}

// Hann-windowed amplitude of `hz` over [from, to) seconds, in dBFS.
double level_db(const std::vector<float>& y, double hz, double from, double to) {
    const std::size_t a = at(from), n = at(to) - a;
    double re = 0.0, im = 0.0, sum = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(n));
        const double ph = 2.0 * kPi * hz * double(i) / kFs;
        re += w * double(y[a + i]) * std::cos(ph);
        im += w * double(y[a + i]) * std::sin(ph);
        sum += w;
    }
    return measure::to_db(2.0 * std::hypot(re, im) / sum);
}

double boost_db(const Chans& y, const Chans& x, double hz, double from, double to) {
    return level_db(y[0], hz, from, to) - level_db(x[0], hz, from, to);
}

// A power chord as a distorted guitar has it: root, fifth and octave with six
// partials each, on both channels.
Chans power_chord(double root, double seconds, double amplitude = 0.05) {
    std::vector<float> m(at(seconds), 0.0f);
    for (const double f : {root, root * 1.4983, root * 2.0})
        for (int k = 1; k <= 6; ++k)
            for (std::size_t i = 0; i < m.size(); ++i)
                m[i] += static_cast<float>(amplitude / k * std::sin(2.0 * kPi * k * f * double(i) / kFs));
    return {m, m};
}

void no_note_is_the_input() {
    const Chans in = measure::noise(kFs, -6.0, 0.5, 11);
    expect(run({{"boost", 12.0f}, {"tail_mode", 1.0f}, {"tail", 400.0f}}, in) == in, "no note: the output is the input, bit for bit");
    // And again once a note has ended.
    const Chans out = run({{"boost", 12.0f}}, in, {note_at(0.0, kE2), note_at(0.05, 0.0)});
    expect(std::equal(out[0].begin() + std::ptrdiff_t(at(0.45)), out[0].end(), in[0].begin() + std::ptrdiff_t(at(0.45))),
           "after the last note too");
    expect(make({{"note", 100.0f}})->latency() == 0, "latency 0");
}

void silence_stays_silent() {
    for (const float mode : {0.0f, 1.0f}) {
        const Chans out = run({{"note", 82.4f}, {"mode", mode}, {"boost", 12.0f}, {"tail_mode", 1.0f}, {"tail_amount", 0.0f}, {"tail", 800.0f}},
                              measure::silence(kFs, 0.5));
        expect(measure::peak(out[0]) == 0.0, "silence in, silence out", measure::peak(out[0]));
    }
}

// The defaults are the setting the owner chose by ear: +6 dB, Q 4, no tail.
void the_defaults_are_the_chosen_ones() {
    auto p = native::make_root();
    using namespace native::root;
    const native::ParamInfo* info = p->descriptor().params;
    expect(info[kMode].def == float(kEnhance) && info[kBoost].def == 6.0f && info[kFocus].def == 4.0f &&
               info[kGlide].def == 25.0f && info[kTailMode].def == float(kWithoutTail),
           "Enhance, 6 dB, Q 4, 25 ms, without tail");
    // A tail as loud as the boost was too much to his ear.
    expect(info[kTailAmount].def <= -10.0f, "a tail starts well under the boost", info[kTailAmount].def);
}

void the_boost_is_at_the_note() {
    for (const double root : {kC2, kE2}) {
        const Chans in = power_chord(root, 2.0);
        const Chans out = run({{"note", float(root)}, {"limit", 0.0f}}, in);
        const double low = boost_db(out, in, root, 1.0, 2.0);
        expect(std::fabs(low - 6.0) < 0.3, "the root rises by Boost", low);
        // A bell of Q 4 a fifth away: 0.96 dB.
        const double fifth = boost_db(out, in, root * 1.4983, 1.0, 2.0);
        expect(std::fabs(fifth) < 1.3, "the fifth stays", fifth);
        const double third = boost_db(out, in, root * 3.0, 1.0, 2.0);
        expect(std::fabs(third) < 0.3, "the third partial stays", third);
    }
}

// The feature: the note changes, the boost moves to the other fundamental.
void the_boost_moves_with_the_note() {
    Chans in = power_chord(kE2, 4.0);
    const Chans g = power_chord(kG2, 4.0);
    for (std::size_t c = 0; c < in.size(); ++c)
        for (std::size_t i = 0; i < in[c].size(); ++i) in[c][i] += g[c][i];
    const Chans out = run({{"note", float(kE2)}, {"boost", 8.0f}, {"focus", 8.0f}, {"limit", 0.0f}}, in,
                          {note_at(2.0, kG2)});
    const double e_first = boost_db(out, in, kE2, 0.5, 1.9), g_first = boost_db(out, in, kG2, 0.5, 1.9);
    const double e_then = boost_db(out, in, kE2, 2.5, 3.9), g_then = boost_db(out, in, kG2, 2.5, 3.9);
    expect(std::fabs(e_first - 8.0) < 0.5, "before the change E is raised", e_first);
    expect(std::fabs(g_then - 8.0) < 0.5, "after it G is raised", g_then);
    expect(e_first - g_first > 4.0, "and not G before", e_first - g_first);
    expect(g_then - e_then > 4.0, "nor E after", g_then - e_then);
}

// A click has energy above 5 kHz; a band gliding under 500 Hz has none.
void note_changes_do_not_click() {
    std::vector<measure::Event> line;
    const double notes[] = {kE2, kG2, kA2, 0.0, kE2, 146.8, 0.0, kA2};
    for (int i = 0; i < 64; ++i) line.push_back(note_at(0.25 + i * 0.0525, notes[i % 8]));
    for (const float mode : {0.0f, 1.0f})
        for (const float tail : {0.0f, 1.0f}) {
            const Settings s = {{"mode", mode}, {"boost", 12.0f}, {"level", 0.0f}, {"tail_mode", tail},
                                {"tail", 800.0f}, {"tail_amount", 0.0f}, {"glide", 5.0f}, {"limit", 0.0f}, {"listen", 1.0f}};
            const Chans out = run(s, measure::zipper_tone(kFs, 4.0, -12.0), line);
            const double added = measure::to_db(measure::peak(out[0], at(0.3)));
            const double click = measure::to_db(measure::hf_residue_peak(out[0], kFs, at(0.1)));
            expect(added > -20.0, "the line sounds", added);
            expect(click < -66.0, "no click on 64 note changes", click);
        }
}

// Each side is raised from its own signal, as two mono instances would.
void each_side_has_its_own_boost() {
    Chans in = power_chord(kE2, 1.5);
    std::fill(in[1].begin(), in[1].end(), 0.0f);
    const Chans out = run({{"note", float(kE2)}, {"limit", 0.0f}}, in);
    expect(measure::peak(out[1]) == 0.0, "a silent side stays silent", measure::peak(out[1]));
    const double left = boost_db(out, in, kE2, 0.7, 1.5);
    expect(std::fabs(left - 6.0) < 0.3, "the other has the whole boost", left);
}

void the_mono_sum_gains_the_whole_boost() {
    Chans in = power_chord(kE2, 1.5);
    const Chans side = measure::sine(kFs, 700.0, -20.0, 1.5, 1);
    for (std::size_t i = 0; i < in[0].size(); ++i) {
        in[0][i] += side[0][i];
        in[1][i] -= side[0][i];
    }
    const Chans out = run({{"note", float(kE2)}, {"boost", 9.0f}, {"tail_mode", 1.0f}, {"tail", 300.0f}, {"limit", 0.0f}}, in);
    std::vector<float> sum_in(in[0].size()), sum_out(in[0].size());
    for (std::size_t i = 0; i < in[0].size(); ++i) {
        sum_in[i] = 0.5f * (in[0][i] + in[1][i]);
        sum_out[i] = 0.5f * (out[0][i] + out[1][i]);
    }
    const double rise = level_db(sum_out, kE2, 0.7, 1.5) - level_db(sum_in, kE2, 0.7, 1.5);
    expect(std::fabs(rise - 9.0) < 0.5, "the mono sum gains the whole boost", rise);
}

// What rings after the note, and the tone, are the same on both sides.
void the_tail_and_the_tone_are_mono() {
    Chans in = measure::concat({measure::sine(kFs, kE2, -12.0, 1.5), measure::silence(kFs, 1.0)});
    std::fill(in[1].begin(), in[1].end(), 0.0f);
    const auto apart = [](const Chans& y, double from) {
        double worst = 0.0;
        for (std::size_t i = at(from); i < y[0].size(); ++i)
            worst = std::max(worst, std::fabs(double(y[0][i]) - double(y[1][i])));
        return worst;
    };
    const Chans tail = run({{"note", float(kE2)}, {"tail_mode", 1.0f}, {"tail_amount", 0.0f}, {"tail", 800.0f}, {"limit", 0.0f}, {"listen", 1.0f}}, in,
                           {note_at(1.5, 0.0)});
    expect(measure::peak(tail[1], at(1.9)) > 1e-4, "the tail rings on both sides", measure::peak(tail[1], at(1.9)));
    expect(apart(tail, 1.9) < 1e-6, "and is one signal", apart(tail, 1.9));
    const Chans tone = run({{"note", float(kE2)}, {"mode", 1.0f}, {"listen", 1.0f}}, in);
    expect(measure::peak(tone[1], at(0.5)) > 1e-3, "the tone is on both sides");
    expect(apart(tone, 0.1) == 0.0, "and is one signal", apart(tone, 0.1));
}

void generate_adds_the_missing_fundamental() {
    // Partials 2 to 6 of E2: a guitar high-passed over its fundamental.
    std::vector<float> m(at(3.0), 0.0f);
    for (int k = 2; k <= 6; ++k)
        for (std::size_t i = 0; i < m.size(); ++i)
            m[i] += static_cast<float>(0.08 * std::sin(2.0 * kPi * k * kE2 * double(i) / kFs));
    const Chans in = {m, m};
    const Chans out = run({{"note", float(kE2)}, {"mode", 1.0f}, {"level", -6.0f}, {"limit", 0.0f}}, in);
    // A sine of the input's power: 0.08 sqrt(5), less 6 dB.
    const double want = measure::to_db(0.08 * std::sqrt(5.0)) - 6.0;
    const double got = level_db(out[0], kE2, 1.0, 3.0);
    expect(std::fabs(got - want) < 1.5, "the tone stands at Level under the input", got - want);
    expect(level_db(in[0], kE2, 1.0, 3.0) < want - 40.0, "which had none");
    // The other Mode only raises what is there.
    const Chans enhanced = run({{"note", float(kE2)}, {"mode", 0.0f}, {"limit", 0.0f}}, in);
    expect(level_db(enhanced[0], kE2, 1.0, 3.0) < want - 20.0, "Enhance makes no fundamental");
}

// A string 15 cents flat of the map: a free sine would beat, and at some moment
// take the fundamental away.
void generate_follows_the_phase() {
    const double played = kE2 * std::exp2(-15.0 / 1200.0);
    const Chans in = measure::sine(kFs, played, -12.0, 4.0);
    const Chans out = run({{"note", float(kE2)}, {"mode", 1.0f}, {"level", -6.0f}, {"limit", 0.0f}}, in);
    double lowest = 1e9;
    for (double t = 0.5; t < 3.8; t += 0.1)
        lowest = std::min(lowest, measure::to_db(measure::rms(out[0], at(t), at(t + 0.1)) /
                                                 measure::rms(in[0], at(t), at(t + 0.1))));
    // In phase +3.5 dB; 20 degrees off costs 0.2.
    expect(lowest > 2.5, "the tone always adds to the string", lowest);
}

void the_limit_holds() {
    for (const float mode : {0.0f, 1.0f}) {
        const Chans out = run({{"note", float(kE2)}, {"mode", mode}, {"boost", 12.0f}, {"level", 0.0f},
                               {"tail_mode", 1.0f}, {"tail", 500.0f}, {"limit", -20.0f}, {"listen", 1.0f}},
                              measure::sine(kFs, kE2, -1.0, 1.5));
        const double peak = measure::to_db(measure::peak(out[0], at(0.1)));
        expect(peak < -19.99, "the added signal stays under Limit", peak);
        expect(peak > -21.0, "and reaches it", peak);
    }
}

void the_key_ducks_what_is_added() {
    const Chans in = measure::sine(kFs, kE2, -12.0, 4.0);
    // The bass plays in the second half.
    const Chans key = measure::concat({measure::silence(kFs, 2.0), measure::sine(kFs, 55.0, -12.0, 2.0)});
    measure::RenderOptions opt;
    opt.sidechain = &key;
    const Settings s = {{"note", float(kE2)}, {"duck", 10.0f}, {"duck_threshold", -40.0f}, {"limit", 0.0f},
                        {"listen", 1.0f}};
    const Chans out = run(s, in, {}, opt);
    const double alone = level_db(out[0], kE2, 1.0, 1.9), under = level_db(out[0], kE2, 3.0, 3.9);
    expect(std::fabs(alone - under - 10.0) < 0.5, "the bass takes Duck off the boost", alone - under);
    const Chans no_key = run(s, in);
    expect(std::fabs(level_db(no_key[0], kE2, 3.0, 3.9) - alone) < 0.1, "no key, no ducking");
}

void the_tail_rings_after_the_note() {
    const Chans in = measure::concat({measure::sine(kFs, kE2, -12.0, 1.5), measure::silence(kFs, 1.5)});
    const auto added = [&](float mode) {
        return run({{"note", float(kE2)}, {"tail_mode", mode}, {"tail", 600.0f}, {"tail_amount", -6.0f}, {"limit", 0.0f}, {"listen", 1.0f}}, in, {note_at(1.5, 0.0)});
    };
    const Chans dry = added(0.0f), wet = added(1.0f);
    const auto held = [](const Chans& y) { return measure::to_db(measure::rms(y[0], at(1.0), at(1.4)) + 1e-9); };
    const auto rung = [](const Chans& y) { return measure::to_db(measure::rms(y[0], at(1.75), at(1.85)) + 1e-9); };
    expect(std::fabs(held(wet) - held(dry)) < 0.3, "a tail does not raise a held note", held(wet) - held(dry));
    expect(rung(dry) - held(dry) < -60.0, "without a tail it stops", rung(dry) - held(dry));
    // Tail amount -6 dB, then 60 dB in 600 ms: -6 - 30 at 300 ms.
    const double fall = rung(wet) - held(wet);
    expect(fall > -41.0 && fall < -31.0, "with one it falls 60 dB in Tail", fall);
    expect(measure::peak(wet[0], at(2.9)) == 0.0, "and ends");
}

// A note that comes back while its resonator still rings takes the Tail set
// now, not the one it was made with.
void a_note_played_again_takes_the_new_tail() {
    const Chans in = measure::sine(kFs, kE2, -12.0, 2.0);
    const measure::Event shorter = {at(0.6), native::root::kTail, 100.0f};
    const Chans out = run({{"note", float(kE2)}, {"tail_mode", 1.0f}, {"tail", 800.0f}, {"tail_amount", 0.0f}, {"limit", 0.0f}, {"listen", 1.0f}}, in,
                          {note_at(0.5, 0.0), shorter, note_at(1.0, kE2), note_at(1.5, 0.0)});
    const double held = measure::to_db(measure::rms(out[0], at(1.4), at(1.5)) + 1e-9);
    const double after = measure::to_db(measure::rms(out[0], at(1.75), at(1.85)) + 1e-9);
    // 100 ms of Tail is 150 dB in 250 ms; 800 ms would be 19.
    expect(after - held < -50.0, "the shorter tail is the one heard", after - held);
}

// Boost and Focus across their ranges: a bell of exactly Boost at the note,
// and off it the bell that Focus draws.
void boost_and_focus_give_their_number() {
    const Chans at_note = measure::sine(kFs, kE2, -18.0, 2.0);
    const Chans above = measure::sine(kFs, 1.5 * kE2, -18.0, 2.0);
    for (const float boost : {0.0f, 3.0f, 12.0f}) {
        const Chans out = run({{"note", float(kE2)}, {"boost", boost}, {"limit", 0.0f}}, at_note);
        const double got = boost_db(out, at_note, kE2, 1.0, 2.0);
        expect(std::fabs(got - boost) < 0.1, "Boost at the note", got);
    }
    const double x = std::tan(kPi * 1.5 * kE2 / kFs) / std::tan(kPi * kE2 / kFs);
    for (const double q : {1.0, 8.0}) {
        const Chans out = run({{"note", float(kE2)}, {"boost", 12.0f}, {"focus", float(q)}, {"limit", 0.0f}}, above);
        const std::complex<double> s(0.0, x), band = (s / q) / (s * s + s / q + 1.0);
        const double want = 20.0 * std::log10(std::abs(1.0 + (std::pow(10.0, 0.6) - 1.0) * band));
        const double got = boost_db(out, above, 1.5 * kE2, 1.0, 2.0);
        expect(std::fabs(got - want) < 0.2, "a fifth up follows Focus", got - want);
    }
}

// Glide is the gate's time: two equal poles of half of it each stand at
// 1 - 3 e^-2 = 0.594 after one Glide.
void glide_is_the_time_it_takes_to_open() {
    const Chans in = measure::sine(kFs, kE2, -12.0, 1.0);
    const Chans out = run({{"note", float(kE2)}, {"glide", 100.0f}, {"limit", 0.0f}, {"listen", 1.0f}}, in);
    const double period = 1.0 / kE2;
    const double share = measure::rms(out[0], at(0.1 - period), at(0.1 + period)) / measure::rms(out[0], at(0.8), at(0.9));
    expect(std::fabs(share - 0.594) < 0.06, "open share after one Glide", share);
}

// Note from its lowest to its highest, and nothing under it. Bypass is the
// input, bit for bit, with everything turned up.
void note_range_and_bypass() {
    const Chans in = measure::sine(kFs, 500.0, -18.0, 1.5);
    const Chans top = run({{"note", 500.0f}, {"limit", 0.0f}}, in);
    const double got = boost_db(top, in, 500.0, 0.7, 1.5);
    expect(std::fabs(got - 6.0) < 0.1, "Boost at the highest note", got);
    expect(run({{"note", 29.0f}, {"boost", 12.0f}}, in) == in, "under 30 Hz there is no note");
    expect(run({{"bypass", 1.0f}, {"note", 500.0f}, {"boost", 12.0f}, {"listen", 1.0f}}, in) == in, "bypass is the input");
}

// Listen is what the unit adds: the output less the input.
void listen_is_the_added_signal() {
    const Chans in = power_chord(kE2, 1.0);
    const Chans all = run({{"note", float(kE2)}, {"limit", 0.0f}}, in);
    const Chans added = run({{"note", float(kE2)}, {"limit", 0.0f}, {"listen", 1.0f}}, in);
    double worst = 0.0;
    for (std::size_t i = at(0.2); i < in[0].size(); ++i)
        worst = std::max(worst, std::fabs(double(all[0][i]) - double(in[0][i]) - double(added[0][i])));
    expect(worst < 1e-6 && measure::peak(added[0], at(0.2)) > 0.01, "Listen plays the added signal", worst);
}

// Tone level, Tail amount and Limit, in the dB their knobs say.
void levels_give_their_number() {
    const Chans in = measure::sine(kFs, kE2, -12.0, 2.0);
    const auto tone = [&](float level) {
        const Chans y = run({{"note", float(kE2)}, {"mode", 1.0f}, {"level", level}, {"limit", 0.0f}, {"listen", 1.0f}}, in);
        return level_db(y[0], kE2, 1.0, 2.0);
    };
    for (const float level : {-36.0f, -14.0f, 0.0f}) {
        const double step = tone(level) - tone(-6.0f);
        expect(std::fabs(step - (level + 6.0)) < 0.2, "Tone level moves by its dB", step);
    }
    const Chans stopped = measure::concat({measure::sine(kFs, kE2, -12.0, 1.5), measure::silence(kFs, 0.5)});
    const auto ring = [&](float amount) {
        const Chans y = run({{"note", float(kE2)}, {"tail_mode", 1.0f}, {"tail", 600.0f}, {"tail_amount", amount}, {"limit", 0.0f}, {"listen", 1.0f}},
                            stopped, {note_at(1.5, 0.0)});
        return measure::to_db(measure::rms(y[0], at(1.75), at(1.85)) + 1e-9);
    };
    for (const float amount : {-30.0f, -14.0f, 0.0f}) {
        const double step = ring(amount) - ring(-6.0f);
        expect(std::fabs(step - (amount + 6.0)) < 0.2, "Tail amount moves by its dB", step);
    }
    for (const float limit : {-36.0f, -10.0f}) {
        const Chans y = run({{"note", float(kE2)}, {"boost", 12.0f}, {"limit", limit}, {"listen", 1.0f}},
                            measure::sine(kFs, kE2, -1.0, 1.0));
        const double peak = measure::to_db(measure::peak(y[0], at(0.1)));
        expect(peak < limit + 0.01 && peak > limit - 1.0, "the added signal stops at Limit", peak);
    }
}

// Duck is the most taken off; Duck threshold is where it starts.
void duck_and_its_threshold_give_their_number() {
    const Chans in = measure::sine(kFs, kE2, -12.0, 2.0);
    const Chans key = measure::sine(kFs, 55.0, -12.0, 2.0);
    measure::RenderOptions opt;
    opt.sidechain = &key;
    const auto added = [&](float duck, float threshold) {
        const Chans y = run({{"note", float(kE2)}, {"duck", duck}, {"duck_threshold", threshold}, {"limit", 0.0f}, {"listen", 1.0f}},
                            in, {}, opt);
        return level_db(y[0], kE2, 1.0, 2.0);
    };
    const double open = added(0.0f, -60.0f);
    for (const float duck : {3.0f, 24.0f}) {
        const double taken = open - added(duck, -60.0f);
        expect(std::fabs(taken - duck) < 0.2, "a loud key takes Duck off", taken);
    }
    expect(std::fabs(open - added(24.0f, 0.0f)) < 0.05, "a key under the threshold takes nothing");
    const double step = added(24.0f, -18.0f) - added(24.0f, -24.0f);
    expect(std::fabs(step - 6.0) < 0.1, "6 dB of threshold is 6 dB less ducking", step);
}

void listen_is_never_bounced() {
    const Chans in = power_chord(kE2, 0.5);
    measure::RenderOptions bounce;
    bounce.transport.offline = true;
    const Settings heard = {{"note", float(kE2)}, {"listen", 1.0f}}, plain = {{"note", float(kE2)}};
    expect(run(heard, in, {}, bounce) == run(plain, in, {}, bounce), "a bounce plays the whole output");
}

void no_heap_call_in_process() {
    auto p = make({{"boost", 9.0f}, {"tail_mode", 1.0f}, {"tail", 400.0f}, {"duck", 6.0f}});
    std::vector<float> l(256, 0.1f), r(256, 0.1f), ol(256), orr(256);
    const float* in[2] = {l.data(), r.data()};
    float* out[2] = {ol.data(), orr.data()};
    const native::AudioBuffers io{in, out, in, 2, 2, 256};
    const long before = g_allocations.load();
    t_counting = true;
    for (int i = 0; i < 400; ++i) {
        const native::ParamEvent e{std::uint32_t(i % 256), native::root::kNote, float(i % 5) * 60.0f};
        const native::ParamEvent m{0, native::root::kMode, float((i / 100) % 2)};
        p->process(io, &e, 1, native::Transport{});
        if (i % 100 == 0) p->process(io, &m, 1, native::Transport{});
    }
    t_counting = false;
    expect(g_allocations.load() == before, "no heap call in process()", double(g_allocations.load() - before));
}

}  // namespace

int main() {
    no_note_is_the_input();
    silence_stays_silent();
    the_defaults_are_the_chosen_ones();
    the_boost_is_at_the_note();
    the_boost_moves_with_the_note();
    note_changes_do_not_click();
    each_side_has_its_own_boost();
    the_mono_sum_gains_the_whole_boost();
    the_tail_and_the_tone_are_mono();
    generate_adds_the_missing_fundamental();
    generate_follows_the_phase();
    the_limit_holds();
    the_key_ducks_what_is_added();
    the_tail_rings_after_the_note();
    a_note_played_again_takes_the_new_tail();
    boost_and_focus_give_their_number();
    glide_is_the_time_it_takes_to_open();
    note_range_and_bypass();
    listen_is_the_added_signal();
    levels_give_their_number();
    duck_and_its_threshold_give_their_number();
    listen_is_never_bounced();
    no_heap_call_in_process();
    if (failed == 0) std::printf("dsp_root: all passed\n");
    return failed == 0 ? 0 : 1;
}
