// SPDX-License-Identifier: GPL-3.0-or-later
//
// The owner's gate for the spectral match's range (2026-12-15): a synthetic
// bus whose spectrum differs from the reference's over the whole guitar range,
// 25 Hz-16 kHz, through the real wide target and the real closed loop
// (run_match, no layers). Checks: the target is not held to 80 Hz-9 kHz or to
// +6 dB; every reachable line ends within the tolerance; the lines past +12 dB
// are reported with the gain they asked for, in the result and in the notes;
// the band where the bus has no signal stays flat and is reported. The bars of
// the existing tests are untouched. Seeded noise, sample-count driven.
#include <cmath>
#include <cstdio>

#include "gr_limits_report.h"
#include "gr_match.h"
#include "gr_wide.h"
#include "guitar_rebuild_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::guitar_rebuild;
using namespace sonora::analyze::test;
namespace sm = sonora::spectral_match;

namespace {

constexpr double kSeconds = 8.0;

// The bus: 20 Hz-20 kHz with nothing at all over 7.0-7.5 kHz (under any floor).
StereoBuffer bus() { return mono_bus({{20, 7000}, {7500, 20000}}, 0.1, kSeconds, 61); }

// The reference: the same family of noise, louder at 30 Hz, quieter at 60 Hz,
// +20 dB across 1300-1500 Hz (past the filter), a reachable +8 dB across the
// fizz band 5-7 kHz (so its ceiling check can fail), +5 dB at 12 kHz, -6 dB at 15 kHz.
StereoBuffer reference() {
    return shaped(mono_bus({{20, 1300}, {1300, 1500, 20.0}, {1500, 5000}, {5000, 7000, 8.0}, {7000, 20000}}, 0.1, kSeconds, 62),
                  [](double f) { return bump_db(f, 30.0, 0.25, 6.0) + bump_db(f, 60.0, 0.25, -8.0) + bump_db(f, 12000.0, 0.2, 5.0) +
                                        bump_db(f, 15000.0, 0.15, -6.0); });
}

std::size_t band_at(const FineCurve& c, double hz) {
    return static_cast<std::size_t>(std::llround(kFinePerOctave * std::log2(hz / c.hz.front())));
}

void test_wide_target() {
    FineCurve r, c;
    std::string err;
    check(measure_wide(reference(), false, r, err) && measure_wide(bus(), false, c, err), "measured: " + err);
    r = smooth_curve(r), c = smooth_curve(c);
    check(std::fabs(c.hz.front() - 25.0) < 1e-9 && c.hz.back() >= 16000.0 && c.hz.back() < 16100.0, "the match grid spans 25 Hz-16 kHz");
    const FineCurve t = wide_target(r, c);
    const std::vector<double> d = wide_deviation(t, c);
    // Each curve is relative to its own loudness, and the reference's boosts raise
    // its loudness: the asks are read against 400 Hz, where nothing was changed.
    const double mid = d[band_at(t, 400.0)];
    auto ask = [&](double hz) { return d[band_at(t, hz)] - mid; };
    check(t.live[band_at(t, 30.0)] && ask(30.0) > 3.0, "30 Hz is asked up: no taper below 150 Hz (" + std::to_string(ask(30.0)) + ")");
    check(ask(6000.0) > 6.5, "the fizz band asks what the reference has, not +6 (" + std::to_string(ask(6000.0)) + ")");
    check(ask(1400.0) > 15.0, "1300-1500 Hz asks past +12 dB");
    check(t.live[band_at(t, 15000.0)] && ask(15000.0) < -3.0, "15 kHz is asked down: the range reaches past 10 kHz");
    check(!t.live[band_at(t, 7250.0)] && d[band_at(t, 7250.0)] == 0.0, "no signal in the bus: the band is left flat");
    bool reported = false;
    for (const auto& run : wide_floor_runs(t)) reported = reported || (run.first < 7250.0 && run.second > 7250.0);
    check(reported, "and reported");
    // Into the filter's bins: whole inside the range, fading out past its edges.
    const std::vector<double> bins = bins_from_curve(t.hz, d, 48000.0);
    const double bin_hz = 48000.0 / double(sm::kFftSize);
    auto at = [&](double f) { return bins[static_cast<std::size_t>(std::llround(f / bin_hz))]; };
    check(std::fabs(at(30.0) - d[band_at(t, 30.0)]) < 0.5, "the bins carry the deviation at 30 Hz");
    check(std::fabs(at(12.0)) < 1e-9 && std::fabs(at(23000.0)) < 1e-9, "and none past half an octave outside the range");
}

void test_closed_loop_full_range() {
    const StereoBuffer b = bus();
    FineCurve r, c;
    std::string err;
    check(measure_wide(reference(), false, r, err) && measure_wide(b, false, c, err), "measured: " + err);
    r = smooth_curve(r), c = smooth_curve(c);
    const FineCurve t = wide_target(r, c);
    const std::vector<double> dev = bins_from_curve(t.hz, wide_deviation(t, c), b.rate);
    MatchSettings ms;
    ms.max_passes = 25;
    MatchOutcome out;
    bool cancelled = false;
    check(run_match(b, {}, dev, ms, out, cancelled, err) && !cancelled, "the loop ran: " + err);
    std::fprintf(stderr, "  full range: %d passes, residual %.2f dB, %zu lines capped, %zu floor runs\n", out.passes, out.max_error_db,
                 out.capped.size(), out.floor_runs.size());

    // Every reachable line within the tolerance: measure the kept result against the asked target.
    std::vector<double> src, got, want;
    check(sm::power_spectrum(b.l, src) && sm::power_spectrum(out.result.l, got), "spectra");
    want = src;
    for (std::size_t k = 0; k < want.size(); ++k) want[k] *= std::pow(10.0, dev[k] / 10.0);
    const std::vector<double> sw = sm::smoothed_db(want, b.rate, 1.0 / 96.0), sg = sm::smoothed_db(got, b.rate, 1.0 / 96.0);
    const sm::LineMask mask = sm::match_lines(src, b.rate, sm::LoopSettings{});
    double wsum = 0.0, dsum = 0.0;
    const double bin_hz = b.rate / double(sm::kFftSize);
    // Unreachable: the +20 dB band (past +12) and the hole, each with a sixth of
    // an octave of skirt. The level is aligned without them, as the loop does.
    auto excluded = [](double f) {
        const double s = std::pow(2.0, 1.0 / 6.0);
        return (f > 1300.0 / s && f < 1500.0 * s) || (f > 7000.0 / s && f < 7500.0 * s);
    };
    for (std::size_t k = mask.lo; k <= mask.hi; ++k)
        if (mask.live[k] && !excluded(double(k) * bin_hz)) wsum += got[k], dsum += got[k] * (sw[k] - sg[k]);
    const double offset = dsum / wsum;
    double worst = 0.0, worst_hz = 0.0;
    for (std::size_t k = mask.lo; k <= mask.hi; ++k) {
        const double f = double(k) * bin_hz;
        if (!mask.live[k] || excluded(f)) continue;
        const double e = std::fabs(sw[k] - sg[k] - offset);
        if (e > worst) worst = e, worst_hz = f;
    }
    check(worst <= ms.tolerance_db, "every reachable line 25 Hz-16 kHz within 1.5 dB (worst " + std::to_string(worst) + " dB at " +
                                        std::to_string(worst_hz) + " Hz)");
    // Fizz is a ceiling: under the target is allowed, over it by the tolerance never.
    // Every live line 5-7 kHz, short only of the smoothing half-width at the hole.
    double over = -1e9, over_hz = 0.0;
    for (std::size_t k = mask.lo; k <= mask.hi; ++k) {
        const double f = double(k) * bin_hz;
        if (mask.live[k] && f >= 5000.0 && f <= 7000.0 / std::pow(2.0, 1.0 / 192.0) && sg[k] + offset - sw[k] > over) over = sg[k] + offset - sw[k], over_hz = f;
    }
    std::fprintf(stderr, "  fizz worst over target %.2f dB at %.0f Hz; worst reachable %.2f dB at %.0f Hz\n", over, over_hz, worst, worst_hz);
    check(over <= ms.tolerance_db, "fizz never above the target plus the tolerance (" + std::to_string(over) + " dB)");

    // Capped lines: reported with the asked gain, held at the limit.
    std::size_t in_band = 0;
    bool sane = !out.capped.empty();
    for (const sm::CappedLine& l : out.capped) {
        if (l.hz >= 1300.0 && l.hz <= 1500.0) ++in_band;
        sane = sane && (l.requested_db > sm::kMaxGainDb || l.requested_db < sm::kMinGainDb) && l.achieved_db <= sm::kMaxGainDb &&
               l.achieved_db >= sm::kMinGainDb;
    }
    check(in_band > 400, "the 1300-1500 Hz lines are reported capped (" + std::to_string(in_band) + ")");
    check(sane, "each with the gain it asked for past the limit and the gain it got");
    std::vector<std::string> notes;
    add_limit_notes(out.capped, out.floor_runs, notes);
    bool noted = false, floor_noted = false;
    for (const auto& n : notes) {
        noted = noted || (n.find(" Hz: ") != std::string::npos && n.find("ask up to +") != std::string::npos && n.find("are held at +") != std::string::npos);
        floor_noted = floor_noted || n.find("left flat") != std::string::npos;
        check(n.size() <= sonora::api::kMaxRebuildText, "a note fits the contract");
    }
    check(noted, "the result's notes say which band asked how much and what it was held at");

    // The hole: never moved (flat but for the loudness trim every line shares), and reported.
    const float hole_gain = out.gain.gain_db[static_cast<std::size_t>(std::llround(7250.0 / bin_hz))];
    bool flat = !mask.live[static_cast<std::size_t>(std::llround(7250.0 / bin_hz))];
    for (std::size_t k = mask.lo; k <= mask.hi; ++k)
        if (!mask.live[k]) flat = flat && out.gain.gain_db[k] == hole_gain;
    check(flat, "lines under the floor all keep one flat gain");
    bool reported = false;
    for (const auto& run : out.floor_runs) reported = reported || (run.first < 7250.0 && run.second > 7250.0);
    check(reported && floor_noted, "the band under the floor is reported, in the result and the notes");
}

void test_notes_bounded() {
    std::vector<sm::CappedLine> many;
    for (int i = 0; i < 40; ++i) many.push_back({100.0 * std::pow(2.0, i / 6.0), 20.0 + i, 12.0});
    HzRuns floor;
    for (int i = 0; i < 60; ++i) floor.emplace_back(30.0 + i * 200.0, 60.0 + i * 200.0);
    std::vector<std::string> notes(10, "x");
    add_limit_notes(many, floor, notes);
    check(notes.size() == sonora::api::kMaxRebuildNotes, "never past the contract's note count");
    for (const auto& n : notes) check(n.size() <= sonora::api::kMaxRebuildText, "never past its length");
    check(notes[10].find("+59.0") != std::string::npos, "the run asking furthest comes first");
}

}  // namespace

int main() {
    test_wide_target();
    test_closed_loop_full_range();
    test_notes_bounded();
    if (failures() == 0) std::puts("dsp_guitar_rebuild_full_range: ok");
    return failures() == 0 ? 0 : 1;
}
