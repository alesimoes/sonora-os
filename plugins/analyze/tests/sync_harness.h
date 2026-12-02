// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks test harness: an in-memory renderer, the run helper, the
// metrics of validation section 3, and the virtual apply of section 2,
// which renders what a report will play with its own ten lines,
// independent of the analyser's join code: it checks the report's meaning,
// not the analyser's opinion of itself.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "sonora/analyze/sync_tracks_report.h"
#include "sync_synth.h"
#include "synctracks/onsets.h"
#include "synctracks/sync_pipeline.h"

namespace sync_test {

using namespace sonora::analyze;
using namespace sonora::analyze::synctracks;
using sync_synth::kRate;
using sync_synth::Notes;

inline int g_failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++sync_test::g_failures;                                                      \
        }                                                                                 \
    } while (0)

inline int finish(const char* suite) {
    if (g_failures) std::fprintf(stderr, "%s: %d check(s) failed\n", suite, g_failures);
    else std::printf("%s: all checks passed\n", suite);
    return g_failures ? 1 : 0;
}

// The proof-of-concept scenarios (ADR-0353 amendment, owner 2026-12-01):
// the same executable run with --poc runs only them, as the ctest test
// poc_<suite> labelled "poc", which the PR gate leaves out by label.
inline bool poc_mode(int argc, char** argv) { return argc > 1 && std::string(argv[1]) == "--poc"; }

inline double ms(double frames) { return 1000.0 * frames / kRate; }

// Units in insertion order; track ids 1, 2, ... in that order.
class Renderer final : public UnitRenderer {
public:
    std::vector<std::pair<std::string, std::vector<std::vector<float>>>> units;
    double rate() const override { return kRate; }
    void add(const std::string& name, std::vector<std::vector<float>> members) { units.emplace_back(name, std::move(members)); }
    void add(const std::string& name, std::vector<float> mono) { add(name, std::vector<std::vector<float>>{std::move(mono)}); }
    bool render(const UnitSpec& u, std::vector<std::vector<float>>& m, std::string&) override {
        for (const auto& x : units)
            if (x.first == u.name) {
                m = x.second;
                return true;
            }
        m.clear();
        return false;
    }
    std::vector<UnitSpec> specs() const {
        std::vector<UnitSpec> v;
        std::uint64_t id = 1;
        for (const auto& x : units) {
            UnitSpec s{x.first, {}};
            for (std::size_t k = 0; k < x.second.size(); ++k) s.track_ids.push_back(id++);
            v.push_back(s);
        }
        return v;
    }
    std::string id_of(const std::string& name) const {
        for (const auto& s : specs())
            if (s.name == name) return std::to_string(s.track_ids.front());
        return "0";
    }
};

struct Run {
    bool ok = false;
    std::string error;
    SyncReport report;
    SyncDiagnostics diag;
    const SyncUnit* unit(const std::string& name) const {
        for (const auto& u : report.units)
            if (u.name == name) return &u;
        return nullptr;
    }
    const UnitDiagnostics* diag_of(const std::string& name) const {
        for (std::size_t i = 0; i < report.units.size(); ++i)
            if (report.units[i].name == name) return &diag.units[i];
        return nullptr;
    }
};

inline Run run(Renderer& r, SyncSettings s) {
    Run out;
    out.ok = run_sync(r, r.specs(), s, nullptr, {}, out.report, out.error, &out.diag);
    if (!out.ok) std::printf("    run_sync: %s\n", out.error.c_str());
    return out;
}

// The scenario tests assert Tight's numbers (1.5 ms, 100 %); the product
// default is Natural (owner, 2026-12-01), so they ask for Tight explicitly.
inline SyncSettings tight() {
    SyncSettings s;
    s.tolerance_ms = 1.5;
    s.strength = 1.0;
    return s;
}

inline SyncSettings with_reference(const Renderer& r, const std::string& name) {
    SyncSettings s = tight();
    s.reference = r.id_of(name);
    return s;
}

inline void describe(const Run& run, const std::string& name) {
    const SyncUnit* u = run.unit(name);
    if (!u) return;
    std::printf("    %s: %s, confidence %.2f, %zu piece(s)%s%s\n", name.c_str(),
                u->reference ? "reference" : u->applied ? "moves" : "left alone", u->confidence, u->segments.size(),
                u->reason.empty() ? "" : ": ", u->reason.c_str());
    if (const UnitDiagnostics* d = run.diag_of(name); d && !u->reference)
        std::printf("      strong %zu, matched %zu, share %.2f, lag %+.2f ms%s, bias %+.2f ms, spread %.2f ms, dev %.2f -> %.2f ms, "
                    "cuts wanted %d, skipped %d\n",
                    d->strong, d->matches.size(), d->stats.share, ms(d->lag.lag), d->lag.ambiguous ? " (ambiguous)" : "",
                    ms(d->stats.bias), ms(d->stats.spread), ms(d->stats.dev), ms(d->dev_after), d->wanted_cuts, d->skipped_joins);
}

// The shift the report gives a source frame: the last segment starting at
// or before it (segment starts are on the original timeline).
inline double shift_at(const SyncUnit& u, double source) {
    double d = 0.0;
    for (const auto& s : u.segments)
        if (double(s.start) <= source) d = double(s.offset);
    return d;
}

// ---- virtual apply ----

inline double sample(const std::vector<float>& x, std::int64_t i) {
    return i >= 0 && i < std::int64_t(x.size()) ? double(x[std::size_t(i)]) : 0.0;
}

// The incoming and outgoing gains at fade position u in [0, 1], as design
// 7.3 and the engine's FadeCurve define each shape.
inline void fade_gains(SyncFade f, double u, double& out, double& in) {
    if (f == SyncFade::equal_power) {
        out = std::cos(0.5 * sync_synth::kPi * u), in = std::sin(0.5 * sync_synth::kPi * u);
        return;
    }
    in = f == SyncFade::s_curve ? 0.5 - 0.5 * std::cos(sync_synth::kPi * u) : u;
    out = 1.0 - in;
}

// Each output frame: x(t - d_k) on piece k, the reported crossfade at each
// join (gain of the incoming side u = clamp((t - a0) / L, 0, 1)).
inline std::vector<double> virtual_apply(const std::vector<float>& x, const SyncUnit& u) {
    std::vector<double> y(x.size(), 0.0);
    if (u.segments.empty()) {
        for (std::size_t t = 0; t < x.size(); ++t) y[t] = x[t];
        return y;
    }
    for (std::int64_t t = 0; t < std::int64_t(x.size()); ++t) {
        std::size_t k = 0;
        while (k < u.joins.size() && t >= u.joins[k].at - u.joins[k].crossfade / 2) ++k;
        double v = sample(x, t - u.segments[k].offset);
        if (k > 0) {
            const SyncJoin& j = u.joins[k - 1];
            const double g = std::clamp(double(t - (j.at - j.crossfade / 2)) / double(j.crossfade), 0.0, 1.0);
            if (g < 1.0) {
                const double a = sample(x, t - j.left_offset), b = sample(x, t - j.right_offset);
                double go = 0.0, gi = 0.0;
                fade_gains(j.shape, g, go, gi);
                v = go * a + gi * b;
            }
        }
        y[std::size_t(t)] = v;
    }
    return y;
}

inline bool in_fade(const SyncUnit& u, std::int64_t t) {
    for (const auto& j : u.joins)
        if (t >= j.at - j.crossfade / 2 && t < j.at - j.crossfade / 2 + j.crossfade) return true;
    return false;
}

// ---- metrics ----

struct JoinFigures {
    double level = 0.0, jump = 0.0, kink = 0.0;
};

// Validation section 3: measured on the virtual apply, against the two
// sides, as design 7.6 defines them.
inline JoinFigures measure(const std::vector<float>& x, const std::vector<double>& y, const SyncJoin& j) {
    JoinFigures f;
    const std::int64_t a0 = j.at - j.crossfade / 2, a1 = a0 + j.crossfade;
    const auto A = [&](std::int64_t t) { return sample(x, t - j.left_offset); };
    const auto B = [&](std::int64_t t) { return sample(x, t - j.right_offset); };
    const auto Y = [&](std::int64_t t) { return t >= 0 && t < std::int64_t(y.size()) ? y[std::size_t(t)] : 0.0; };
    const std::int64_t w = std::int64_t(0.02 * kRate), hop = std::int64_t(0.005 * kRate), m1 = std::int64_t(0.001 * kRate);
    for (std::int64_t t = a0 - w; t + w <= a1 + w; t += hop) {
        double ey = 0, ex = 0;
        for (std::int64_t i = t; i < t + w; ++i) {
            double go = 0.0, u = 0.0;
            fade_gains(j.shape == SyncFade::equal_power ? SyncFade::linear : j.shape,
                       std::clamp(double(i - a0) / double(j.crossfade), 0.0, 1.0), go, u);
            ey += Y(i) * Y(i), ex += (1 - u) * A(i) * A(i) + u * B(i) * B(i);
        }
        const double e = std::sqrt(ex / double(w));
        if (e > 1e-5) f.level = std::max(f.level, std::fabs(20.0 * std::log10(std::max(std::sqrt(ey / double(w)), 1e-9) / e)));
    }
    double sy = 0, sab = 0, ky = 0, kab = 0;
    for (std::int64_t t = a0 - m1; t <= a1 + m1; ++t) {
        sy = std::max(sy, std::fabs(Y(t) - Y(t - 1)));
        sab = std::max({sab, std::fabs(A(t) - A(t - 1)), std::fabs(B(t) - B(t - 1))});
        ky = std::max(ky, std::fabs(Y(t) - 2 * Y(t - 1) + Y(t - 2)));
        kab = std::max({kab, std::fabs(A(t) - 2 * A(t - 1) + A(t - 2)), std::fabs(B(t) - 2 * B(t - 1) + B(t - 2))});
    }
    // K_fade (design 7.6): the curvature any smooth fade of length L must
    // have between sides that differ by D0 in value and D1 in slope.
    double d0 = 0, d1 = 0;
    for (std::int64_t t = a0; t < a1; ++t) {
        d0 = std::max(d0, std::fabs(B(t) - A(t)));
        d1 = std::max(d1, std::fabs((B(t) - B(t - 1)) - (A(t) - A(t - 1))));
    }
    const double L = double(std::max<std::int64_t>(1, j.crossfade));
    const double kfade = sync_synth::kPi * d1 / L + sync_synth::kPi * sync_synth::kPi * d0 / (2.0 * L * L);
    const double kref = std::max(kab, kfade);
    f.jump = sab > 1e-6 ? sy / sab : 0.0;
    f.kink = kref > 1e-9 ? ky / kref : 0.0;
    return f;
}

struct Residuals {
    double median = 0.0, within3 = 0.0, within8 = 0.0, p95 = 0.0, max = 0.0;
    std::vector<double> per_note;  // ms, signed
};

// Per note: true deviation + the applied shift of its piece, less the
// control's shift there (`control` null: none).
inline Residuals residuals(const Notes& notes, const SyncUnit& u, const SyncUnit* control, const Notes* control_notes) {
    Residuals r;
    std::vector<double> a;
    for (std::size_t i = 0; i < notes.size(); ++i) {
        double v = notes[i].dev + shift_at(u, notes[i].at());
        if (control && control_notes) v -= shift_at(*control, (*control_notes)[i].at());
        r.per_note.push_back(ms(v));
        a.push_back(std::fabs(ms(v)));
    }
    if (a.empty()) return r;
    std::sort(a.begin(), a.end());
    r.median = a[a.size() / 2];
    r.p95 = a[std::min(a.size() - 1, std::size_t(0.95 * double(a.size())))];
    r.max = a.back();
    r.within3 = double(std::count_if(a.begin(), a.end(), [](double v) { return v <= 3.0; })) / double(a.size());
    r.within8 = double(std::count_if(a.begin(), a.end(), [](double v) { return v <= 8.0; })) / double(a.size());
    return r;
}

// Validation section 1 (54fa0e7e2): r_i = dev_i + d_piece(i) + c_i, with
// c_i the delta the control run (every deviation 0) reports for the same
// note. Only the notes in `use` count. S6b's ruling (2026-12-01): a note is
// eligible when matched in the control (at least 90 % of the notes must
// be); an eligible note unmatched in the run is excluded (at most 5 % of the
// eligible). `rms_before` and `rms_after` are the test's own unweighted RMS
// over the eligible, non-excluded notes of dev_i + c_i and of r_i (ms):
// every `dev_after <= x * dev_before` bound is asserted on them.
struct TruthResiduals {
    Residuals r;
    std::size_t notes = 0, eligible = 0, used = 0, excluded = 0;
    double rms_before = 0.0, rms_after = 0.0;
    bool exclusions_ok() const { return eligible * 10 >= notes * 9 && excluded * 20 <= eligible; }
    double ratio() const { return rms_before > 0.0 ? rms_after / rms_before : 0.0; }
};

inline const Match* match_near(const UnitDiagnostics& d, double at, double reach) {
    const Match* best = nullptr;
    for (const Match& m : d.matches)
        if (std::fabs(m.at - at) <= reach && (!best || std::fabs(m.at - at) < std::fabs(best->at - at))) best = &m;
    return best;
}

inline TruthResiduals truth_residuals(const Notes& n, const Run& run, const Run& control, const std::vector<bool>& use,
                                      bool clear_only = false) {
    TruthResiduals t;
    const SyncUnit* u = run.unit("unit");
    const UnitDiagnostics* d = run.diag_of("unit");
    const UnitDiagnostics* c = control.diag_of("unit");
    if (!u || !d || !c) return t;
    const double reach = 0.015 * 48000.0;  // a note's own onset, never a neighbour's
    std::vector<double> a;
    double sb = 0.0, sa = 0.0;
    for (std::size_t i = 0; i < n.size(); ++i) {
        if (!use[i]) continue;
        ++t.notes;
        const Match* k = match_near(*c, n[i].time, reach);
        if (!k) continue;
        ++t.eligible;
        const Match* m = match_near(*d, n[i].at(), reach);
        if (!m) {
            ++t.excluded;
            continue;
        }
        if (clear_only && m->conf < 0.5) continue;
        const double before = ms(n[i].dev + k->delta);
        const double v = ms(n[i].dev + double(shift_at(*u, n[i].at())) + k->delta);
        sb += before * before, sa += v * v;
        t.r.per_note.push_back(v);
        a.push_back(std::fabs(v));
    }
    t.used = a.size();
    if (a.empty()) return t;
    t.rms_before = std::sqrt(sb / double(a.size()));
    t.rms_after = std::sqrt(sa / double(a.size()));
    std::sort(a.begin(), a.end());
    t.r.median = a[a.size() / 2];
    t.r.p95 = a[std::min(a.size() - 1, std::size_t(0.95 * double(a.size())))];
    t.r.max = a.back();
    t.r.within3 = double(std::count_if(a.begin(), a.end(), [](double v) { return v <= 3.0; })) / double(a.size());
    t.r.within8 = double(std::count_if(a.begin(), a.end(), [](double v) { return v <= 8.0; })) / double(a.size());
    return t;
}

inline void print_residuals(const char* what, const Residuals& r) {
    std::printf("    %s residual: median %.2f ms, p95 %.2f ms, max %.2f ms, within 3 ms %.0f %%, within 8 ms %.0f %%\n", what,
                r.median, r.p95, r.max, 100.0 * r.within3, 100.0 * r.within8);
}

// The source note a join starts: the first note at or after the incoming
// segment's start on the original timeline.
inline std::size_t join_note(const Notes& notes, const SyncJoin& j) {
    const double s = double(j.at - j.right_offset);
    for (std::size_t i = 0; i < notes.size(); ++i)
        if (notes[i].at() >= s) return i;
    return notes.size();
}

inline std::vector<Onset> onsets_of(const std::vector<float>& x) {
    std::vector<Onset> o;
    detect_onsets({x}, kRate, nullptr, o);
    return o;
}

inline std::vector<float> to_float(const std::vector<double>& y) { return std::vector<float>(y.begin(), y.end()); }

inline std::size_t count_strong(const std::vector<Onset>& v, float min) {
    return std::size_t(std::count_if(v.begin(), v.end(), [&](const Onset& o) { return o.strength >= min; }));
}

// I3: the same number of strong attacks after, and no strong source
// attack's [start, end], as either side plays it, inside a fade.
inline bool attacks_kept(const std::vector<float>& x, const SyncUnit& u, double& ratio) {
    const auto src = onsets_of(x);
    const auto out = onsets_of(to_float(virtual_apply(x, u)));
    const std::size_t a = count_strong(src, 0.5), b = count_strong(out, 0.5);
    ratio = a ? double(b) / double(a) : 1.0;
    bool clear = true;
    for (const auto& j : u.joins) {
        const double a0 = double(j.at - j.crossfade / 2), a1 = a0 + double(j.crossfade);
        for (const Onset& o : src) {
            if (o.strength < 0.5) continue;
            for (double d : {double(j.left_offset), double(j.right_offset)})
                if (o.start + d < a1 && o.end + d > a0) clear = false;
        }
    }
    return clear;
}

}  // namespace sync_test
