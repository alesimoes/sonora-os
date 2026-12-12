// SPDX-License-Identifier: GPL-3.0-or-later
//
// The controls that act on a running hum: a Mains change in the middle of a
// locked hum (the old table must not be subtracted for a block), and Learn
// (a press starts fast learning; a Learn that is already held when the
// instance is prepared, as a restored state would be, does not).
#include <cstdio>

#include "suite_common.h"

namespace sonora::native::suites::dehum_tests {

namespace {

Chans slice(const Chans& x, std::size_t from, std::size_t to) {
    Chans r(x.size());
    for (std::size_t c = 0; c < x.size(); ++c) r[c].assign(x[c].begin() + static_cast<std::ptrdiff_t>(from), x[c].begin() + static_cast<std::ptrdiff_t>(to));
    return r;
}

// Locked on 60 Hz, then Mains goes to 50 Hz: in that block the table of the
// 60 Hz hum is gone, so the output is the input and not the input less a hum
// the processor no longer follows.
void mains_change(Suite& s) {
    humtest::Spec sp;
    sp.guitar = false;
    sp.seconds = 10.0;
    const humtest::Signal sig = humtest::make(sp);
    const Chans x = to_chans(sig);
    auto p = make_prepared(s, {{"mains", 2.0f}, {"depth", 40.0f}, {"adapt", 1.0f}});
    const auto at = static_cast<std::size_t>(8.0 * kFs);
    measure::render(*p, slice(x, 0, at));
    measure::set(*p, "mains", 1.0f);
    const Chans in = slice(x, at, at + 128);
    const Chans y = measure::render(*p, in);
    double worst = 0.0;
    for (std::size_t c = 0; c < in.size(); ++c) {
        for (std::size_t i = 0; i < in[c].size(); ++i) worst = std::max(worst, std::fabs(static_cast<double>(y[c][i]) - in[c][i]));
    }
    s.check_le("Mains 60 to 50 Hz in a locked hum: first block, largest |out - in|", worst, s.bar("dehum.mains_change_block_abs"), "abs");
}

double rms_from(const Chans& y, double from_s, double to_s) {
    double e = 0.0;
    const auto a = static_cast<std::size_t>(from_s * kFs), b = static_cast<std::size_t>(to_s * kFs);
    for (std::size_t i = a; i < b; ++i) e += static_cast<double>(y[0][i]) * y[0][i];
    return std::sqrt(e / static_cast<double>(b - a));
}

// A hum 10 dB louder from 8 s on, with Adapt at 10 s: the template follows
// slowly. Learn pressed at 8 s follows faster (three seconds at 4x); the same
// Learn value held from the start (a restored state) is not a press.
void learn(Suite& s) {
    humtest::Spec sp;
    sp.guitar = false;
    sp.seconds = 14.0;
    humtest::Signal sig = humtest::make(sp);
    const auto at = static_cast<std::size_t>(8.0 * kFs);
    for (std::size_t i = at; i < sig.size(); ++i) sig.hum[i] *= 3.1623;
    const Chans x = to_chans(sig);
    const Config base = {{"mains", 2.0f}, {"depth", 40.0f}, {"adapt", 10.0f}};

    auto run = [&](bool press, bool held_at_start) {
        Config c = base;
        if (held_at_start) c.push_back({"learn", 1.0f});
        auto p = make_prepared(s, c);
        const Chans a = measure::render(*p, slice(x, 0, at));
        if (press) measure::set(*p, "learn", 1.0f);
        const Chans b = measure::render(*p, slice(x, at, sig.size()));
        Chans y(a.size());
        for (std::size_t ch = 0; ch < a.size(); ++ch) {
            y[ch] = a[ch];
            y[ch].insert(y[ch].end(), b[ch].begin(), b[ch].end());
        }
        return rms_from(y, 10.0, 12.0);
    };
    const double plain = run(false, false), pressed = run(true, false), restored = run(false, true);
    const double gain = db(plain / pressed), diff = std::fabs(db(plain / restored));
    s.check("Learn pressed at a level step: residual 2 to 4 s later, less than without", gain, s.bar("dehum.learn_gain_db"),
            gain >= s.bar("dehum.learn_gain_db"), "dB");
    s.check_le("Learn already held when prepared: residual against no Learn", diff, s.bar("dehum.learn_restored_diff_db"), "dB");
}

}  // namespace

void control(Suite& s) {
    mains_change(s);
    learn(s);
}

}  // namespace sonora::native::suites::dehum_tests
