// SPDX-License-Identifier: GPL-3.0-or-later
//
// What AS De-Hum must leave alone: a sustained note 3.5 Hz from a harmonic,
// the pick attacks, a signal with no hum at all, silence, and the depth at 0.
#include <cstdio>

#include "suite_common.h"

namespace sonora::native::suites::dehum_tests {

namespace {

// A sustained note beside a 60 Hz hum: its level in the output against what
// went in, in dB, over the 1 s from 8 s.
void sustained_notes(Suite& s) {
    struct Note {
        double hz;
        const char* name;
        const char* bar;
    };
    // 123.47 is 3.5 Hz from the 2nd harmonic, 246.94 6.9 Hz from the 4th and
    // the first partial of the 3rd above it, 329.63 is 29 Hz from either.
    for (const Note& n : {Note{123.47, "B2 123.47 Hz", "note_b2_db"}, Note{246.94, "B3 246.94 Hz", "note_b3_db"},
                          Note{329.63, "E4 329.63 Hz", "note_e4_db"}}) {
        humtest::Spec sp;
        sp.guitar = false;
        sp.seconds = 10.0;
        sp.hum_dbfs = -30.0;
        const humtest::Signal sig = humtest::make(sp);
        const double amp = std::pow(10.0, -30.0 / 20.0);
        Chans x = to_chans(sig);
        for (auto& ch : x) {
            for (std::size_t i = 0; i < ch.size(); ++i) {
                ch[i] += static_cast<float>(amp * std::sin(2.0 * humtest::kPi * n.hz * static_cast<double>(i) / kFs));
            }
        }
        auto p = make_prepared(s, {{"mains", 2.0f}, {"depth", 40.0f}});
        const Chans y = measure::render(*p, x);
        const auto a = static_cast<std::size_t>(8.0 * kFs), b = static_cast<std::size_t>(9.0 * kFs);
        const double got = db(tone_level(y[0], n.hz, kFs, a, b) / amp);
        s.check_le(std::string("Track, sustained note ") + n.name + " beside 60 Hz hum: level change", std::fabs(got),
                   s.bar(std::string("dehum.") + n.bar), "dB");
    }
}

// The pick: with no hum, what comes out of an attack is what went in.
void attacks(Suite& s) {
    humtest::Spec sp;
    sp.hum = false;
    sp.seconds = 12.0;
    sp.guitar_dbfs = -20.0;
    const humtest::Signal sig = humtest::make(sp);
    for (int notch = 0; notch < 2; ++notch) {
        Config cfg = {{"mains", 2.0f}, {"depth", 40.0f}};
        if (notch) cfg.push_back({"mode", 1.0f});
        auto p = make_prepared(s, cfg);
        const Chans x = to_chans(sig);
        const Chans y = measure::render(*p, x);
        double worst = -300.0;
        int count = 0;
        for (double t : sig.onsets) {
            if (t < 4.0) continue;  // settled
            const auto a = static_cast<std::size_t>((t - 0.005) * kFs), b = static_cast<std::size_t>((t + 0.03) * kFs);
            if (b >= sig.size()) continue;
            double num = 0.0, pk = 0.0;
            for (std::size_t i = a; i < b; ++i) {
                const double d = static_cast<double>(y[0][i]) - x[0][i];
                num += d * d;
                pk = std::max(pk, std::fabs(static_cast<double>(x[0][i])));
            }
            worst = std::max(worst, db(std::sqrt(num / static_cast<double>(b - a)) / std::max(pk, 1e-9)));
            ++count;
        }
        char note[96];
        std::snprintf(note, sizeof note, "%d attacks, worst, RMS of (out - in) over -5..+30 ms re the attack's peak", count);
        if (notch) {
            // A notch rings by construction; reported, not held (ADR-0370).
            s.info("Notch, pick attacks with no hum (reported)", worst, "dB", note);
        } else {
            s.check_le("Track, pick attacks with no hum: residual re attack peak", worst,
                       s.bar("dehum.attack_residual_db"), "dB", note);
        }
    }
}

// The same attacks with the hum in: what the pick leaves of the guitar must
// not be touched by the removal, measured as (output - clean guitar), which
// holds the hum's remainder too, against the attack's peak.
void attacks_with_hum(Suite& s) {
    humtest::Spec sp;
    sp.seconds = 12.0;
    sp.guitar_dbfs = -20.0;
    const humtest::Signal sig = humtest::make(sp);
    const Config cfg = {{"mains", 2.0f}, {"depth", 40.0f}};
    auto p = make_prepared(s, cfg);
    const Chans y = measure::render(*p, to_chans(sig));
    // The same hum alone: what the hum leaves in the output, so that what the
    // guitar's own attacks lose can be told from it.
    humtest::Spec hp = sp;
    hp.guitar = false;
    const humtest::Signal hum_only = humtest::make(hp);
    auto q = make_prepared(s, cfg);
    const Chans yh = measure::render(*q, to_chans(hum_only));
    double worst_total = -300.0, worst_alt = -300.0, worst_hum = -300.0;
    int count = 0;
    for (double t : sig.onsets) {
        if (t < 4.0) continue;
        const auto a = static_cast<std::size_t>((t - 0.005) * kFs), b = static_cast<std::size_t>((t + 0.03) * kFs);
        if (b >= sig.size()) continue;
        double total = 0.0, alt = 0.0, rem = 0.0, pk = 0.0;
        for (std::size_t i = a; i < b; ++i) {
            const double d = static_cast<double>(y[0][i]) - sig.guitar[i];
            const double h = yh[0][i];
            total += d * d;
            alt += (d - h) * (d - h);
            rem += h * h;
            pk = std::max(pk, std::fabs(sig.guitar[i]));
        }
        const double n = static_cast<double>(b - a);
        worst_total = std::max(worst_total, db(std::sqrt(total / n) / std::max(pk, 1e-9)));
        worst_alt = std::max(worst_alt, db(std::sqrt(alt / n) / std::max(pk, 1e-9)));
        worst_hum = std::max(worst_hum, db(std::sqrt(rem / n) / std::max(pk, 1e-9)));
        ++count;
    }
    char note[160];
    std::snprintf(note, sizeof note, "%d attacks with 60 Hz hum at -30 dBFS, depth 40 dB, -5..+30 ms; hum remainder alone %.1f dB", count,
                  worst_hum);
    s.check_le("Track, pick attacks with hum: (out - clean guitar) re attack peak", worst_total, s.bar("dehum.attack_hum_db"), "dB", note);
    s.check_le("Track, pick attacks with hum: the guitar's own change (out - hum-only out - guitar) re attack peak", worst_alt,
               s.bar("dehum.attack_alteration_db"), "dB", note);
}

// No hum on the input: nothing may come out that was not put in, at the
// default and at the deepest setting; silence stays silent to the bit; depth
// 0 is the input.
void null_and_silence(Suite& s) {
    humtest::Spec sp;
    sp.hum = false;
    sp.seconds = 10.0;
    sp.guitar_dbfs = -20.0;
    const humtest::Signal sig = humtest::make(sp);
    const Chans x = to_chans(sig);
    for (float depth : {30.0f, 60.0f}) {
        for (float mains : {0.0f, 2.0f}) {
            auto p = make_prepared(s, {{"mains", mains}, {"depth", depth}});
            const Chans y = measure::render(*p, x);
            double num = 0.0, den = 0.0;
            for (std::size_t i = 0; i < sig.size(); ++i) {
                const double d = static_cast<double>(y[0][i]) - x[0][i];
                num += d * d;
                den += static_cast<double>(x[0][i]) * x[0][i];
            }
            char label[128];
            std::snprintf(label, sizeof label, "Track, null with no hum, depth %.0f dB, mains %s: RMS of (out - in) re in",
                          depth, mains == 0.0f ? "Auto" : "60");
            s.check_le(label, db(std::sqrt(num / den)), s.bar("dehum.null_db"), "dB");
        }
    }
    {
        auto p = make_prepared(s, {{"mains", 2.0f}, {"depth", 60.0f}});
        const Chans z = measure::render(*p, measure::silence(kFs, 4.0));
        double worst = 0.0;
        for (const auto& ch : z) for (float v : ch) worst = std::max(worst, std::fabs(static_cast<double>(v)));
        s.check_le("Track, silence in: largest output sample", worst, 0.0, "abs");
    }
    for (float depth : {30.0f, 60.0f}) {
        auto p = make_prepared(s, {{"mains", 2.0f}, {"depth", depth}, {"mode", 1.0f}});
        const Chans y = measure::render(*p, x);
        double num = 0.0, den = 0.0;
        for (std::size_t i = 0; i < sig.size(); ++i) {
            const double d = static_cast<double>(y[0][i]) - x[0][i];
            num += d * d;
            den += static_cast<double>(x[0][i]) * x[0][i];
        }
        char label[128];
        std::snprintf(label, sizeof label, "Notch, no hum, depth %.0f dB: RMS of (out - in) re in", depth);
        s.check_le(label, db(std::sqrt(num / den)), s.bar("dehum.notch_null_db"), "dB", "a bank of resonators is not an exact null");
    }
    {
        // Depth 0 removes nothing: the output is the input, bit for bit, hum or not.
        humtest::Spec hs;
        hs.seconds = 6.0;
        const humtest::Signal h = humtest::make(hs);
        auto p = make_prepared(s, {{"mains", 2.0f}, {"depth", 0.0f}});
        const Chans in = to_chans(h);
        const Chans y = measure::render(*p, in);
        double worst = 0.0;
        for (std::size_t c = 0; c < 2; ++c) for (std::size_t i = 0; i < h.size(); ++i) worst = std::max(worst, std::fabs(static_cast<double>(y[c][i]) - in[c][i]));
        s.check_le("Track, depth 0 dB with hum: largest |out - in|", worst, 0.0, "abs");
    }
    {
        // Notch: silence stays silent; between two harmonics the bank leaves the level alone.
        auto p = make_prepared(s, {{"mains", 2.0f}, {"depth", 60.0f}, {"mode", 1.0f}});
        const Chans z = measure::render(*p, measure::silence(kFs, 2.0));
        double worst = 0.0;
        for (const auto& ch : z) for (float v : ch) worst = std::max(worst, std::fabs(static_cast<double>(v)));
        s.check_le("Notch, silence in: largest output sample", worst, 0.0, "abs");
        auto q = make_prepared(s, {{"mains", 2.0f}, {"depth", 40.0f}, {"mode", 1.0f}});
        const Chans t = measure::render(*q, measure::sine(kFs, 90.0, -12.0, 2.0));
        const auto a = static_cast<std::size_t>(1.0 * kFs);
        const double g = db(measure::rms(t[0], a, t[0].size()) / (std::pow(10.0, -12.0 / 20.0) / std::sqrt(2.0)));
        s.check_le("Notch, 90 Hz between the 1st and 2nd harmonic of 60 Hz: level change", std::fabs(g),
                   s.bar("dehum.notch_between_db"), "dB");
    }
}

// Top and Listen: harmonics above Top are left alone; Listen is exactly what
// Track takes out.
void top_and_listen(Suite& s) {
    humtest::Spec sp;
    sp.guitar = false;
    sp.seconds = 10.0;
    const humtest::Signal sig = humtest::make(sp);
    const Chans x = to_chans(sig);
    auto p = make_prepared(s, {{"mains", 2.0f}, {"depth", 40.0f}, {"top", 3000.0f}});
    const Chans y = measure::render(*p, x);
    std::vector<double> residual(sig.size());
    for (std::size_t i = 0; i < sig.size(); ++i) residual[i] = static_cast<double>(y[0][i]) - sig.guitar[i];
    const auto a = static_cast<std::size_t>(6.0 * kFs), b = static_cast<std::size_t>(10.0 * kFs);
    const auto before = humtest::harmonic_levels(sig.hum, sig, a, b, 133);
    const auto after = humtest::harmonic_levels(residual, sig, a, b, 133);
    double low = 1e9, high = -1e9;
    for (int k = 1; k <= 133; ++k) {
        const double red = db(before[k] / std::max(after[k], 1e-30));
        if (k * 60 <= 2900) low = std::min(low, red);
        if (k * 60 >= 3200) high = std::max(high, std::fabs(red));
    }
    s.check("Top 3 kHz: reduction of harmonics below it", low, s.bar("dehum.top_below_db"), low >= s.bar("dehum.top_below_db"), "dB");
    s.check_le("Top 3 kHz: change of harmonics above it", high, s.bar("dehum.top_above_db"), "dB");

    auto l = make_prepared(s, {{"mains", 2.0f}, {"depth", 40.0f}, {"listen", 1.0f}});
    const Chans yl = measure::render(*l, x);
    auto n = make_prepared(s, {{"mains", 2.0f}, {"depth", 40.0f}});
    const Chans yn = measure::render(*n, x);
    double worst = 0.0;
    for (std::size_t i = 0; i < sig.size(); ++i) worst = std::max(worst, std::fabs(static_cast<double>(yl[0][i]) + yn[0][i] - x[0][i]));
    s.check_le("Listen + output = input: largest difference", worst, s.bar("dehum.listen_sum_abs"), "abs");
}

// Mono and stereo at the four rates the plan names: reported latency is 0.
void zero_latency(Suite& s) {
    int bad = 0;
    for (double fs : {44100.0, 48000.0, 88200.0, 96000.0}) {
        for (std::uint32_t ch : {1u, 2u}) {
            for (float mode : {0.0f, 1.0f}) {
                auto p = s.make();
                measure::apply(*p, {{"mode", mode}});
                p->prepare(fs, 128, ch);
                bad += p->latency() != 0;
            }
        }
    }
    s.check_le("latency reported, mono and stereo, 44.1/48/88.2/96 kHz, Track and Notch: nonzero reports", bad, 0.0, "count");
}

}  // namespace

void preservation(Suite& s) {
    zero_latency(s);
    sustained_notes(s);
    attacks(s);
    attacks_with_hum(s);
    null_and_silence(s);
    top_and_listen(s);
}

}  // namespace sonora::native::suites::dehum_tests
