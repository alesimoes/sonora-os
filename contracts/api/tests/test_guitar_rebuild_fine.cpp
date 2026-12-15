// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild's fine detail (ADR-0379 §5): the 1/96-octave grid, the curve
// checks, the EQ chain caps sized for AS EQ, the closed loop's report and
// the tolerance the window enables Apply on.
#include <cmath>
#include <cstdio>
#include <string>

#include "sonora/api/fake_guitar_rebuild.h"
#include "sonora/api/guitar_rebuild.h"

using namespace sonora::api;
using sonora::api::testing::fake_rebuild_proposal;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool mentions(const std::string& text, const char* what) {
    if (text.find(what) != std::string::npos) return true;
    std::fprintf(stderr, "  expected \"%s\" in: %s\n", what, text.c_str());
    return false;
}

bool refused(const RebuildProposal& p, const char* what) {
    std::string why;
    RebuildProposal out;
    const bool valid = validate_rebuild_proposal(p, why);
    const std::string in_memory = why;
    const bool decoded = decode_rebuild_proposal(encode_rebuild_proposal(p), out, why);
    return !valid && !decoded && mentions(in_memory, what) && mentions(why, what);
}

void grid_is_one_ninety_sixth_octave_or_finer() {
    // log2(10000/80) = 6.97 octaves.
    CHECK(rebuild_curve_points(96.0) == 669);
    CHECK(rebuild_curve_points(288.0) == 2007);
    CHECK(rebuild_curve_points(288.0) <= kMaxRebuildCurvePoints);
    CHECK(rebuild_curve_points(48.0) == 0);
    CHECK(rebuild_curve_points(289.0) == 0);
    CHECK(rebuild_curve_hz(96.0, 0) == kRebuildCurveLowHz);
    CHECK(std::fabs(rebuild_curve_hz(96.0, 96) - 160.0) < 1e-9);
    CHECK(rebuild_curve_hz(96.0, 668) <= kRebuildCurveHighHz);
}

void fine_proposal_round_trips() {
    const RebuildProposal p = fake_rebuild_proposal();
    CHECK(p.target.curve.db.size() == 669);
    RebuildProposal back;
    std::string why;
    CHECK(decode_rebuild_proposal(encode_rebuild_proposal(p), back, why) && back == p);
    RebuildProposal with_filter = p;
    with_filter.match_gain = p.target.curve;
    CHECK(decode_rebuild_proposal(encode_rebuild_proposal(with_filter), back, why) &&
          back == with_filter);
    CHECK(std::string(rebuild_stop_name(RebuildStop::PrecisionExhausted)) == "precision_exhausted");
}

void curves_are_checked() {
    RebuildProposal p = fake_rebuild_proposal();
    p.current.curve.db.pop_back();
    CHECK(refused(p, "current curve needs 669 points"));
    p = fake_rebuild_proposal();
    p.target.curve.db[10] = 61.0;
    CHECK(refused(p, "target curve has a point out of range"));
    p = fake_rebuild_proposal();
    p.predicted.measure.curve.db.clear();
    CHECK(refused(p, "predicted curve"));
    p = fake_rebuild_proposal();
    p.current.curve.points_per_octave = 192.0;
    p.current.curve.db.assign(rebuild_curve_points(192.0), 0.0);
    CHECK(refused(p, "one grid"));
    p = fake_rebuild_proposal();
    p.match_gain.db.assign(3, 0.0);
    CHECK(refused(p, "match_gain curve"));
    p = fake_rebuild_proposal();
    p.predicted.iterations = 0;
    CHECK(refused(p, "iterations"));
}

void render_reference_is_checked() {
    RebuildProposal p = fake_rebuild_proposal();
    CHECK(p.render.rendered());
    std::string why;
    CHECK(validate_rebuild_proposal(p, why));
    p.render = RebuildRender{};
    CHECK(validate_rebuild_proposal(p, why));   // a preview: nothing rendered
    p.render.sidecar = "Audio Files/x.spectral.json";
    CHECK(refused(p, "without an audio_file"));
    p = fake_rebuild_proposal();
    p.render.audio_file = "Audio Files/../take.wav";
    CHECK(refused(p, "under Audio Files/"));
    p = fake_rebuild_proposal();
    p.render.gains_file = "/tmp/g.spectral.f32";
    CHECK(refused(p, "under Audio Files/"));
    p = fake_rebuild_proposal();
    p.render.fft_size = 100000;
    CHECK(refused(p, "fft_size"));
    p = fake_rebuild_proposal();
    p.render.fft_size = 32768;
    CHECK(refused(p, "fft_size"));
    p = fake_rebuild_proposal();
    p.render.phase = SpectralPhase::Linear;
    RebuildProposal back;
    CHECK(decode_rebuild_proposal(encode_rebuild_proposal(p), back, why) && back == p);
    CHECK(std::string(spectral_phase_name(SpectralPhase::Linear)) == "linear");
}

void eq_chain_fits_as_eq() {
    RebuildProposal p = fake_rebuild_proposal();
    p.corrective_eq.clear();
    for (int i = 0; i < 32; ++i)
        p.corrective_eq.push_back({RebuildEqKind::Bell, 100.0 + 100.0 * i, -1.0, kMaxRebuildEqQ});
    CHECK(rebuild_eq_insert_count(p.corrective_eq) == 8);
    std::string why;
    CHECK(validate_rebuild_proposal(p, why));
    p.corrective_eq.push_back({RebuildEqKind::Bell, 5000.0, -1.0, 2.0});
    CHECK(refused(p, "more than 8 AS EQ inserts"));
    p = fake_rebuild_proposal();
    p.corrective_eq[1].q = kMaxRebuildEqQ + 0.1;
    CHECK(refused(p, "EQ band is out of range"));
    p.corrective_eq.assign(kMaxRebuildEqBands + 1, {RebuildEqKind::Bell, 1000.0, 0.0, 1.0});
    CHECK(refused(p, "more than 40 EQ bands"));
}

void tolerance_is_fine_and_fizz_never_over() {
    std::string why;
    RebuildProposal p = fake_rebuild_proposal();
    CHECK(rebuild_within_tolerance(p, why));
    // One point 1.6 dB over the target at about 1 kHz is a miss.
    std::size_t at_1k = 0;
    while (rebuild_curve_hz(96.0, at_1k) < 1000.0) ++at_1k;
    p.predicted.measure.curve.db[at_1k] = p.target.curve.db[at_1k] + 1.6;
    CHECK(!rebuild_within_tolerance(p, why) && mentions(why, "fine residual -1.6 dB"));
    // Fizz 0.1 dB over the target is a miss: a ceiling, owner 2026-12-15.
    p = fake_rebuild_proposal();
    std::size_t at_7k = 0;
    while (rebuild_curve_hz(96.0, at_7k) < 7000.0) ++at_7k;
    p.predicted.measure.curve.db[at_7k] = p.target.curve.db[at_7k] + 0.1;
    CHECK(!rebuild_within_tolerance(p, why) && mentions(why, "fizz over target"));
    // Outside 150 Hz-5 kHz below fizz, a deviation does not count.
    p = fake_rebuild_proposal();
    p.predicted.measure.curve.db[0] = p.target.curve.db[0] + 4.0;
    CHECK(rebuild_within_tolerance(p, why));
    p.predicted.loudness_delta_lu = 0.6;
    CHECK(!rebuild_within_tolerance(p, why) && mentions(why, "loudness"));
}

}  // namespace

int main() {
    grid_is_one_ninety_sixth_octave_or_finer();
    fine_proposal_round_trips();
    curves_are_checked();
    render_reference_is_checked();
    eq_chain_fits_as_eq();
    tolerance_is_fine_and_fizz_never_over();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
