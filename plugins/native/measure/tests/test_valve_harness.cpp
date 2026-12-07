// SPDX-License-Identifier: GPL-3.0-or-later
// Plan plugins.valve_drive, slice H: the drive harness and the bars of the
// colour plugins' REAL DEFAULT MODE (tube, saturator, tape, mix-bus colour).
//
// Three kinds of line per plugin, all from its quality.json "valve_harness":
//  - default mode: the processor as a new instance opens it (quality left
//    alone), ALIAS at the plan's drives against the plan's bar. Where the
//    default mode fails today the case carries "known_failing": "PR-n" and
//    is printed as "KNOWN FAILING until PR-n": the bar stays at the plan's
//    figure (never loosened) and the line does not turn the suite red. A
//    marked case that starts to meet its bar fails the suite, so the marker
//    cannot outlive the fix.
//  - eco, and explicit audit rows: the measured figures of the audit of
//    2026-12-07 for explicitly chosen qualities, which the later PRs leave
//    alone; held within audit_tolerance_db.
//  - level match, small signal, harmonics, DC: reported, and level match
//    barred the same way (known failing until the auto-level PR).
// The metric itself is checked first on synthetic signals.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/measure/drive.h"
#include "sonora/native/mixbus.h"
#include "sonora/native/saturator.h"
#include "sonora/native/tape.h"
#include "sonora/native/tube.h"

using namespace sonora;
using measure::DriveRun;
using measure::Suite;

namespace {

constexpr double kPi = 3.14159265358979323846;
int failures = 0;

void expect(bool ok, const char* what, double got) {
    std::printf("%s %s (%.2f)\n", ok ? "ok  " : "FAIL", what, got);
    if (!ok) ++failures;
}

// ---- the metric on signals whose answer is known -------------------------------

void metric_self_test() {
    const double fs = 48000.0;
    const std::size_t from = 8192, n = from + 32768;
    const double f0 = measure::kAliasToneHz;
    std::vector<float> y(n);
    auto fill = [&](double h2, double stray) {
        for (std::size_t i = 0; i < n; ++i) {
            const double t = static_cast<double>(i) / fs;
            y[i] = static_cast<float>(0.5 * std::sin(2.0 * kPi * f0 * t) + h2 * std::sin(2.0 * kPi * 2.0 * f0 * t) +
                                      stray * std::sin(2.0 * kPi * 7123.0 * t));
        }
    };
    fill(0.0, 0.0);
    expect(measure::read_tone(y, from, fs, f0).alias_dbc < -120.0, "pure tone: alias below -120 dBc",
           measure::read_tone(y, from, fs, f0).alias_dbc);
    // A harmonic is distortion, not an alias: -40 dBc of H2 must not count.
    fill(0.005, 0.0);
    const auto h = measure::read_tone(y, from, fs, f0);
    expect(h.alias_dbc < -120.0, "H2 at -40 dBc is not counted as alias", h.alias_dbc);
    expect(std::fabs(h.harmonic_dbc[0] + 40.0) < 0.1, "H2 read within 0.1 dB of -40 dBc", h.harmonic_dbc[0]);
    // An inharmonic component is: -60 dBc at 7123 Hz reads -60 within 1 dB.
    fill(0.0, 0.0005);
    const auto s = measure::read_tone(y, from, fs, f0);
    expect(std::fabs(s.alias_dbc + 60.0) < 1.0, "a stray tone at -60 dBc reads -60 +-1 dB", s.alias_dbc);
    expect(std::fabs(s.out_dbfs - 20.0 * std::log10(0.5)) < 0.01, "fundamental level", s.out_dbfs);
    // Naive clipping at 48 kHz folds its harmonics: the metric must see it.
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / fs;
        y[i] = static_cast<float>(std::tanh(8.0 * 0.5 * std::sin(2.0 * kPi * f0 * t)));
    }
    const auto c = measure::read_tone(y, from, fs, f0);
    expect(c.alias_dbc > -60.0, "naive tanh at 48 kHz folds: alias above -60 dBc", c.alias_dbc);
}

// ---- reading the bars ------------------------------------------------------------------

double num_of(const json::Value* v, double fallback = 0.0) {
    double d = fallback;
    if (v != nullptr) v->to_double(d);
    return d;
}

const json::Value* sub(const json::Value* v, const char* key) { return v != nullptr ? v->find(key) : nullptr; }

std::string str_of(const json::Value* v) { return v != nullptr && v->is_string() ? v->text() : std::string(); }

DriveRun run_for(Suite& s, const json::Value* cfg, double fs, int quality) {
    DriveRun r;
    r.make = [&s] { return s.make(); };
    r.fs = fs;
    r.quality = quality;
    r.drive_id = str_of(sub(cfg, "drive_param"));
    if (const json::Value* b = sub(cfg, "config")) {
        for (const auto& kv : b->members()) r.base.emplace_back(kv.first, static_cast<float>(num_of(&kv.second)));
    }
    return r;
}

std::string drive_text(const std::string& id, double d) {
    char b[96];
    std::snprintf(b, sizeof b, "%s %+.0f", id.c_str(), d);
    return b;
}

// A bar with an optional "known failing until PR-n" marker. Returns nothing:
// the verdict goes into the suite.
void bar_case(Suite& s, const std::string& what, double value, double bar, const std::string& unit,
              const std::string& known) {
    const bool meets = value <= bar;
    if (known.empty()) {
        s.check(what, value, bar, meets, unit);
    } else if (meets) {
        s.check(what, value, bar, false, unit,
                "marked known failing until " + known + " but meets the bar: remove the marker");
    } else {
        std::printf("KNOWN FAILING until %s: %s = %.1f %s, bar %.1f %s\n", known.c_str(), what.c_str(), value,
                    unit.c_str(), bar, unit.c_str());
        s.check(what, value, bar, true, unit, "KNOWN FAILING until " + known + ": the bar is the plan's, not loosened");
    }
}

void default_mode(Suite& s, const json::Value* cfg) {
    const DriveRun run = run_for(s, cfg, 48000.0, -1);
    const std::string id = str_of(sub(cfg, "drive_param"));
    const json::Value* cases = sub(sub(cfg, "default_mode"), "cases");
    for (const auto& c : cases->items()) {
        const double d = num_of(sub(&c, "drive"));
        const auto r = measure::measure_alias(run, static_cast<float>(d));
        bar_case(s, "default mode, " + drive_text(id, d) + ", 5 kHz -6 dBFS: alias", r.tone.alias_dbc,
                 num_of(sub(&c, "bar_dbc")), "dBc", str_of(sub(&c, "known_failing")));
    }
}

void sweep(Suite& s, const json::Value* cfg) {
    const DriveRun run = run_for(s, cfg, 48000.0, -1);
    const std::string id = str_of(sub(cfg, "drive_param"));
    for (const auto& dv : sub(cfg, "sweep")->items()) {
        const double d = num_of(&dv);
        const auto r = measure::measure_alias(run, static_cast<float>(d));
        std::string note = "H2..H7 dBc";
        for (double h : r.tone.harmonic_dbc) {
            char b[24];
            std::snprintf(b, sizeof b, " %.1f", h);
            note += h > -900.0 ? b : " -";  // "-": above 0.49 fs, not measurable
        }
        char tail[96];
        std::snprintf(tail, sizeof tail, ", out %.2f dBFS, DC %.1f dBFS, latency %u", r.tone.out_dbfs, r.tone.dc_dbfs,
                      r.latency);
        note += tail;
        s.info("default mode sweep, " + drive_text(id, d) + ": alias", r.tone.alias_dbc, "dBc", note);
    }
}

void eco_and_audit(Suite& s, const json::Value* cfg) {
    const std::string id = str_of(sub(cfg, "drive_param"));
    const double eco_bar = num_of(sub(cfg, "eco_dbc"));
    const DriveRun eco = run_for(s, cfg, 48000.0, 0);
    for (const auto& dv : sub(cfg, "eco_drives")->items()) {
        const double d = num_of(&dv);
        const auto r = measure::measure_alias(eco, static_cast<float>(d));
        s.check_le("eco, " + drive_text(id, d) + ", 5 kHz -6 dBFS: alias", r.tone.alias_dbc, eco_bar, "dBc");
    }
    const double tol = num_of(sub(cfg, "audit_tolerance_db"));
    const double floor_db = num_of(sub(cfg, "audit_floor_dbc"));
    for (const auto& a : sub(cfg, "audit")->items()) {
        const int q = static_cast<int>(num_of(sub(&a, "quality")));
        const double d = num_of(sub(&a, "drive")), want = num_of(sub(&a, "alias_dbc"));
        const auto r = measure::measure_alias(run_for(s, cfg, 48000.0, q), static_cast<float>(d));
        const std::string what = "audit, quality " + std::to_string(q) + ", " + drive_text(id, d) + ": alias";
        // Under the floor the figure is the metric's own noise (a few dB
        // either way in float): barred to the floor, not to the number.
        if (want <= floor_db) {
            s.check_le(what, r.tone.alias_dbc, floor_db, "dBc", "audit " + std::to_string(want) + " dBc, held to the floor");
        } else {
            s.check(what, r.tone.alias_dbc, want, std::fabs(r.tone.alias_dbc - want) <= tol, "dBc",
                    "within +-" + std::to_string(tol) + " dB of the audit");
        }
    }
}

void level_match(Suite& s, const json::Value* cfg) {
    const json::Value* lm = sub(cfg, "level_match");
    if (lm == nullptr) return;
    const DriveRun run = run_for(s, cfg, 48000.0, -1);
    const std::string id = str_of(sub(cfg, "drive_param"));
    double lo = 1e9, hi = -1e9;
    std::string rows;
    for (const auto& dv : sub(lm, "drives")->items()) {
        const double d = num_of(&dv);
        const double g = measure::measure_level_gain_db(run, static_cast<float>(d));
        lo = std::fmin(lo, g);
        hi = std::fmax(hi, g);
        char b[64];
        std::snprintf(b, sizeof b, " %+.0f:%+.2f", d, g);
        rows += b;
    }
    s.info("level match, 1 kHz -18 dBFS, gain by drive" + std::string(" (") + id + ")", hi - lo, "dB", "gain dB at" + rows);
    bar_case(s, "level match, drive sweep: spread of the output level", hi - lo, num_of(sub(lm, "max_spread_db")), "dB",
             str_of(sub(lm, "known_failing")));
}

void small_signal(Suite& s, const json::Value* cfg) {
    const DriveRun run = run_for(s, cfg, 48000.0, -1);
    for (double f : {100.0, 1000.0, 10000.0}) {
        const double g = measure::measure_small_signal_db(run, 0.0f, f);
        s.info("small signal, " + drive_text(run.drive_id, 0.0) + ", " + std::to_string(static_cast<int>(f)) + " Hz, -60 dBFS: gain", g, "dB");
    }
}

int one(const char* name, measure::Factory make, const std::string& quality, const std::string& report_dir) {
    measure::Args args;
    args.quality_path = quality;
    args.report_dir = report_dir;
    Suite s(std::string("valve_harness_") + name, std::move(make), args);
    const json::Value* cfg = s.quality("valve_harness");
    if (cfg == nullptr) {
        s.fail("quality.json has no valve_harness section");
        return s.finish();
    }
    default_mode(s, cfg);
    eco_and_audit(s, cfg);
    level_match(s, cfg);
    sweep(s, cfg);
    small_signal(s, cfg);
    return s.finish();
}

}  // namespace

// usage: test_valve_harness <report dir> <tube.json> <saturator.json> <tape.json> <mixbus.json>
int main(int argc, char** argv) {
    if (argc != 6) {
        std::fprintf(stderr, "usage: test_valve_harness <report dir> <tube> <saturator> <tape> <mixbus> quality.json\n");
        return 2;
    }
    metric_self_test();
    int bad = failures;
    bad += one("tube", native::make_tube, argv[2], argv[1]);
    bad += one("saturator", native::make_saturator, argv[3], argv[1]);
    bad += one("tape", native::make_tape, argv[4], argv[1]);
    bad += one("mixbus", native::make_mixbus, argv[5], argv[1]);
    return bad == 0 ? 0 : 1;
}
