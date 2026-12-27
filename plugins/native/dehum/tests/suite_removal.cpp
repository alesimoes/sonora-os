// SPDX-License-Identifier: GPL-3.0-or-later
//
// Hum reduction: per harmonic, from the hum's own lock-in on the true mains
// phase (so a drifting hum is measured as exactly as a steady one) of what
// the processor leaves of it, y minus the guitar that went in. Settled means
// after 4 s; the window is 4 s long.
#include <cstdio>

#include "suite_common.h"

namespace sonora::native::suites::dehum_tests {

namespace {

// dehum_notch.h's kNotchMaxHarmonics: the bank's size, set by class B's CPU bar.
constexpr int kNotchCap = 32;

struct Reduction {
    double min_db = 1e9, median_db = 0.0, top_db = 0.0, min_high_db = 1e9;
    int min_n = 0, count = 0;
};

// Reduction of each harmonic n = 1..N (n f0 <= 8 kHz) between t0 and t1 s.
Reduction measure_reduction(const humtest::Signal& sig, const std::vector<float>& y, double fs, double t0,
                            double t1, double f0_at_window, int cap = 1000) {
    const auto a = static_cast<std::size_t>(t0 * fs), b = static_cast<std::size_t>(t1 * fs);
    std::vector<double> residual(sig.size());
    for (std::size_t i = 0; i < sig.size(); ++i) residual[i] = static_cast<double>(y[i]) - sig.guitar[i];
    const int n = std::min(cap, static_cast<int>(8000.0 / f0_at_window));
    const std::vector<double> before = humtest::harmonic_levels(sig.hum, sig, a, b, n);
    const std::vector<double> after = humtest::harmonic_levels(residual, sig, a, b, n);
    Reduction r;
    std::vector<double> all;
    for (int k = 1; k <= n; ++k) {
        const double red = db(before[k] / std::max(after[k], 1e-30));
        all.push_back(red);
        if (red < r.min_db) {
            r.min_db = red;
            r.min_n = k;
        }
        if (k * f0_at_window >= 4000.0) r.min_high_db = std::min(r.min_high_db, red);
    }
    std::sort(all.begin(), all.end());
    r.median_db = all[all.size() / 2];
    r.top_db = db(before[n] / std::max(after[n], 1e-30));
    r.count = n;
    return r;
}

struct Case {
    const char* name;
    double f0_start, f0_end;
    bool guitar;
    double hum_dbfs;
    const char* bar;  // quality.json key under "dehum.reduction"
    double mains;
    double t0, t1;
    double guitar_dbfs = -40.0;
};

void report(Suite& s, const std::string& label, const Reduction& r, const std::string& bar_key, bool lower_is_ok_high) {
    char note[160];
    std::snprintf(note, sizeof note, "min at n=%d, median %.1f dB, top harmonic %.1f dB, %d harmonics", r.min_n,
                  r.median_db, r.top_db, r.count);
    s.check(label + ": minimum over harmonics", r.min_db, s.bar("dehum.reduction." + bar_key + "_min_db"),
            r.min_db >= s.bar("dehum.reduction." + bar_key + "_min_db"), "dB", note);
    if (lower_is_ok_high) {
        s.check(label + ": minimum over harmonics above 4 kHz", r.min_high_db,
                s.bar("dehum.reduction." + bar_key + "_high_db"),
                r.min_high_db >= s.bar("dehum.reduction." + bar_key + "_high_db"), "dB");
    }
}

// One render of a case, Track or Notch.
Reduction run_case(Suite& s, const Case& c, bool notch) {
    humtest::Spec sp;
    sp.f0_start = c.f0_start;
    sp.f0_end = c.f0_end;
    sp.guitar = c.guitar;
    sp.hum_dbfs = c.hum_dbfs;
    sp.guitar_dbfs = c.guitar_dbfs;
    sp.ramp_len = 10.0;  // the drift cases run at 0.1 Hz/s
    sp.seconds = 12.0;
    const humtest::Signal sig = humtest::make(sp);
    Config cfg = {{"mains", static_cast<float>(c.mains)}, {"depth", 40.0f}};
    if (notch) cfg.push_back({"mode", 1.0f});
    auto p = make_prepared(s, cfg);
    const Chans y = measure::render(*p, to_chans(sig));
    // The harmonics that stay under 8 kHz through the whole window.
    const double fmax = std::max(sig.f0[static_cast<std::size_t>(c.t0 * kFs)], sig.f0[static_cast<std::size_t>(c.t1 * kFs) - 1]);
    return measure_reduction(sig, y[0], kFs, c.t0, c.t1, fmax, notch ? kNotchCap : 1000);
}

// Auto must choose the mains from the signal alone, within 3 s of audio of
// the hum being there, and say which on the f0 meter.
void auto_choice(Suite& s, std::uint32_t block) {
    measure::RenderOptions opt;
    opt.block = block;
    // The host's block length is in the label only away from the harness's
    // own 128, so the labels the reports already carry do not change.
    const std::string host = block == 128 ? std::string() : " (" + std::to_string(block) + "-frame host)";
    for (double f0 : {60.0, 50.0}) {
        humtest::Spec sp;
        sp.f0_start = sp.f0_end = f0;
        sp.guitar_dbfs = -40.0;
        sp.seconds = 6.0;
        const humtest::Signal sig = humtest::make(sp);
        auto p = s.make();
        measure::apply(*p, {{"mains", 0.0f}, {"depth", 40.0f}});
        p->prepare(kFs, block, 2);
        auto* base = dynamic_cast<ProcessorBase*>(p.get());
        const Chans x = to_chans(sig);
        const std::size_t three = static_cast<std::size_t>(3.0 * kFs);
        Chans head(2), tail(2);
        for (int c = 0; c < 2; ++c) {
            head[c].assign(x[c].begin(), x[c].begin() + three);
            tail[c].assign(x[c].begin() + three, x[c].end());
        }
        measure::render(*p, head, {}, opt);
        plugin::TelemetrySnapshot snap;
        base->telemetry().read(snap);
        const double est = snap.meters[dehum::kMeterF0];
        char label[96];
        std::snprintf(label, sizeof label, "Auto on %.0f Hz hum: f0 meter after 3 s, error", f0);
        s.check_le(label + host, std::fabs(est - f0), s.bar("dehum.auto_f0_error_hz"), "Hz");
        s.check_le(std::string("Auto on ") + std::to_string(static_cast<int>(f0)) + " Hz hum: lamp at 3 s is locked or locking" + host,
                   2.0 - snap.meters[dehum::kMeterStatus], 1.0, "state (0 = searching)");
        const Chans rest = measure::render(*p, tail, {}, opt);
        // Auto removes, not only finds: the reduction over 4 to 6 s.
        std::vector<float> whole(head[0].size(), 0.0f);
        whole.insert(whole.end(), rest[0].begin(), rest[0].end());
        const Reduction red = measure_reduction(sig, whole, kFs, 4.0, 6.0, f0);
        std::snprintf(label, sizeof label, "Auto on %.0f Hz hum: median reduction over 4 to 6 s", f0);
        const double floor_db = s.bar(f0 < 55.0 ? "dehum.auto_median_50_db" : "dehum.auto_median_60_db");
        s.check(label + host, red.median_db, floor_db, red.median_db >= floor_db, "dB");
    }
}

// A channel with no hum on it comes out as it went in: one mains, but the
// amplitude and phase of each harmonic are per channel.
void stereo_independence(Suite& s) {
    humtest::Spec sp;
    sp.guitar_dbfs = -40.0;
    sp.seconds = 8.0;
    const humtest::Signal sig = humtest::make(sp);
    auto p = make_prepared(s, {{"mains", 2.0f}, {"depth", 40.0f}});
    const Chans x = to_chans(sig, 2, true);
    const Chans y = measure::render(*p, x);
    const auto a = static_cast<std::size_t>(5.0 * kFs);
    double num = 0.0, den = 0.0;
    for (std::size_t i = a; i < sig.size(); ++i) {
        const double d = static_cast<double>(y[1][i]) - x[1][i];
        num += d * d;
        den += static_cast<double>(x[1][i]) * x[1][i];
    }
    s.check_le("stereo: the channel with no hum, output - input re input", db(std::sqrt(num / den)),
               s.bar("dehum.stereo_clean_channel_db"), "dB");
    // And the channel that has it is cleaned.
    const Reduction r = measure_reduction(sig, y[0], kFs, 5.0, 8.0, 60.0);
    s.check("stereo: the channel with hum, median reduction", r.median_db, s.bar("dehum.stereo_hum_channel_db"),
            r.median_db >= s.bar("dehum.stereo_hum_channel_db"), "dB");
}

}  // namespace

void removal(Suite& s) {
    // Track.
    const Case track_cases[] = {
        {"60 Hz, hum alone", 60.0, 60.0, false, -30.0, "hum60", 2.0, 7.0, 11.0},
        {"50 Hz, hum alone", 50.0, 50.0, false, -30.0, "hum50", 1.0, 7.0, 11.0},
        {"60 Hz, hum alone, -40 dBFS fundamental", 60.0, 60.0, false, -40.0, "hum60_quiet", 2.0, 7.0, 11.0},
        {"60 Hz, hum alone, -20 dBFS fundamental", 60.0, 60.0, false, -20.0, "hum60_loud", 2.0, 7.0, 11.0},
        {"60 Hz drifting 59.5 to 60.5 Hz at 0.1 Hz/s, hum alone", 59.5, 60.5, false, -30.0, "drift60", 2.0, 5.5, 9.5},
        {"50 Hz drifting 49.5 to 50.5 Hz at 0.1 Hz/s, hum alone", 49.5, 50.5, false, -30.0, "drift50", 1.0, 5.5, 9.5},
        {"60 Hz under a guitar (-40 dBFS)", 60.0, 60.0, true, -30.0, "guitar60", 2.0, 7.0, 11.0},
        {"50 Hz under a guitar (-40 dBFS)", 50.0, 50.0, true, -30.0, "guitar50", 1.0, 7.0, 11.0},
        {"60 Hz drifting under a guitar (-40 dBFS)", 59.5, 60.5, true, -30.0, "guitar_drift60", 2.0, 5.5, 9.5},
        {"50 Hz drifting under a guitar (-40 dBFS)", 49.5, 50.5, true, -30.0, "guitar_drift50", 1.0, 5.5, 9.5},
        // A guitar 12 dB over the hum's own level: the case the plan's bar is hardest on.
        {"60 Hz under a loud guitar (-18 dBFS)", 60.0, 60.0, true, -30.0, "guitar18_60", 2.0, 7.0, 11.0, -18.0},
    };
    for (const Case& c : track_cases) {
        report(s, std::string("Track, ") + c.name, run_case(s, c, false), c.bar, c.guitar);
    }
    // Notch.
    const Case notch_cases[] = {
        {"60 Hz, hum alone", 60.0, 60.0, false, -30.0, "notch60", 2.0, 7.0, 11.0},
        {"50 Hz drifting 49.5 to 50.5 Hz, hum alone", 49.5, 50.5, false, -30.0, "notch_drift50", 1.0, 5.5, 9.5},
    };
    for (const Case& c : notch_cases) report(s, std::string("Notch, ") + c.name, run_case(s, c, true), c.bar, false);
    // 128 is the harness's block; 256 and 1024 are what a host runs at, where
    // Auto never chose 60 Hz (audit 2026-12-27, 12 of 12 cases).
    for (std::uint32_t block : {128u, 256u, 1024u}) auto_choice(s, block);
    stereo_independence(s);
}

}  // namespace sonora::native::suites::dehum_tests
