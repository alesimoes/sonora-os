// SPDX-License-Identifier: GPL-3.0-or-later
//
// The controls that act on a running hum: a Mains change in the middle of a
// locked hum (the old table must not be subtracted for a block), and Learn
// (a press starts fast learning; a Learn that is already held when the
// instance is prepared, as a restored state would be, does not).
#include <cstdio>

#include "sonora/native/state.h"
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

// A hum of 5 s alone, Hold, then a guitar 12 dB over it: held or not, no
// harmonic may come out louder than it went in (audit 2026-12-27: 2 to 8 dB).
void hold_under_guitar(Suite& s) {
    humtest::Spec sp;
    sp.seconds = 12.0;
    sp.guitar_dbfs = -18.0;
    humtest::Signal sig = humtest::make(sp);
    const auto at = static_cast<std::size_t>(5.0 * kFs);
    for (std::size_t i = 0; i < at; ++i) sig.guitar[i] = 0.0;
    const Chans x = to_chans(sig);
    auto p = make_prepared(s, {{"mains", 2.0f}, {"depth", 40.0f}});
    const Chans head = measure::render(*p, slice(x, 0, at));
    measure::set(*p, "hold", 1.0f);
    const Chans tail = measure::render(*p, slice(x, at, sig.size()));
    std::vector<double> residual(sig.size(), 0.0);
    for (std::size_t i = at; i < sig.size(); ++i) residual[i] = static_cast<double>(tail[0][i - at]) - sig.guitar[i];
    const auto a = static_cast<std::size_t>(7.0 * kFs), b = static_cast<std::size_t>(11.0 * kFs);
    const auto before = humtest::harmonic_levels(sig.hum, sig, a, b, 133);
    const auto after = humtest::harmonic_levels(residual, sig, a, b, 133);
    double raised = -300.0;
    for (int k = 1; k <= 133; ++k) raised = std::max(raised, db(after[k] / std::max(before[k], 1e-30)));
    s.check_le("Hold, then a guitar 12 dB over the hum: largest rise of a harmonic", raised, s.bar("dehum.hold_raise_db"), "dB");
    // Held with nothing else playing, it removes as it did.
    auto q = make_prepared(s, {{"mains", 2.0f}, {"depth", 40.0f}});
    humtest::Spec alone = sp;
    alone.guitar = false;
    const humtest::Signal hum = humtest::make(alone);
    const Chans xh = to_chans(hum);
    measure::render(*q, slice(xh, 0, at));
    measure::set(*q, "hold", 1.0f);
    const Chans held = measure::render(*q, slice(xh, at, hum.size()));
    double num = 0.0, den = 0.0;
    for (std::size_t i = a; i < b; ++i) {
        num += static_cast<double>(held[0][i - at]) * held[0][i - at];
        den += hum.hum[i] * hum.hum[i];
    }
    const double kept = db(std::sqrt(den / std::max(num, 1e-300)));
    s.check("Hold on the hum alone: reduction kept", kept, s.bar("dehum.hold_alone_db"), kept >= s.bar("dehum.hold_alone_db"), "dB");
}

// What a new insert does with nothing touched but Mains: Notch, on a hum under
// a louder guitar, where Track removed nothing. An old state that does not
// name the mode keeps Track.
void new_insert(Suite& s) {
    auto p = make_dehum();
    s.check("new insert: Mode is Notch", p->param(dehum::kMode), 1.0, p->param(dehum::kMode) == 1.0f, "step");
    measure::set(*p, "mains", 2.0f);
    p->prepare(kFs, 128, 2);
    humtest::Spec sp;
    sp.guitar_dbfs = -18.0;
    const humtest::Signal sig = humtest::make(sp);
    const Chans y = measure::render(*p, to_chans(sig));
    std::vector<double> residual(sig.size());
    for (std::size_t i = 0; i < sig.size(); ++i) residual[i] = static_cast<double>(y[0][i]) - sig.guitar[i];
    const auto a = static_cast<std::size_t>(7.0 * kFs), b = static_cast<std::size_t>(11.0 * kFs);
    const auto before = humtest::harmonic_levels(sig.hum, sig, a, b, 32);
    const auto after = humtest::harmonic_levels(residual, sig, a, b, 32);
    std::vector<double> red;
    for (int k = 1; k <= 32; ++k) red.push_back(db(before[k] / std::max(after[k], 1e-30)));
    std::sort(red.begin(), red.end());
    s.check("new insert, 60 Hz under a loud guitar: median reduction of harmonics 1 to 32", red[16],
            s.bar("dehum.new_insert_median_db"), red[16] >= s.bar("dehum.new_insert_median_db"), "dB");
    std::string err;
    auto old = make_dehum();
    const bool ok = load_state(*old, R"({"processor":"org.sonora.dehum","state_version":1,"params":{"mains":2}})", err);
    s.check("a state without a mode keeps Track", old->param(dehum::kMode), 0.0, ok && old->param(dehum::kMode) == 0.0f, "step", err);
}

}  // namespace

void control(Suite& s) {
    mains_change(s);
    learn(s);
    hold_under_guitar(s);
    new_insert(s);
}

}  // namespace sonora::native::suites::dehum_tests
