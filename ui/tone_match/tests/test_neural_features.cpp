// SPDX-License-Identifier: GPL-3.0-or-later
//
// The result rows and the badge (spec section 2): the verdict chip of each
// feature from its residual and gate, the tier the whole result earns, the
// reason shown verbatim, and the rule that the window never shows a better
// word than the measurement.
#include "sonora/ui_tone_match/neural_features.h"

#include "sonora/analyze/tonematch_neural_fakes.h"
#include "tone_match_test_support.h"

using namespace sonora::ui_tone_match;
namespace analyze = sonora::analyze;
namespace tmc = sonora::tonematch;

namespace {

analyze::TonematchNeuralReport report(tmc::Mode mode, tmc::Tier tier, std::vector<analyze::FeatureRow> rows) {
    analyze::TonematchNeuralReport r = analyze::fakes::fake_neural_report(mode);
    r.tier = tier;
    r.features = std::move(rows);
    return r;
}

int test_badge_words_and_names() {
    CHECK_EQ_STR(make_badge(TierKind::Exact).text, "EXACT CAPTURE");
    CHECK_EQ_STR(make_badge(TierKind::Matched).text, "MATCHED");
    CHECK_EQ_STR(make_badge(TierKind::Approximate).text, "APPROXIMATE");
    CHECK_EQ_STR(make_badge(TierKind::NotReached).text, "NOT REACHED");
    CHECK_EQ_STR(make_badge(TierKind::NotReached).key, "not_reached");
    CHECK_EQ_STR(tier_word(TierKind::Exact), "Exact capture");
    CHECK(ceiling_of(NeuralMode::Capture) == TierKind::Exact);
    CHECK(ceiling_of(NeuralMode::Isolated) == TierKind::Matched);
    CHECK(ceiling_of(NeuralMode::Mix) == TierKind::Approximate);
    return 0;
}

int test_a_row_within_its_gate_is_within() {
    const auto j = judge_features(report(tmc::Mode::Isolated, tmc::Tier::Matched,
                                         {{"spectrum", "dB", 0.8f, 1.0f, true, ""}}));
    CHECK(j.rows.size() == 1);
    CHECK_EQ_STR(j.rows[0].chip, "WITHIN");
    CHECK_EQ_STR(j.rows[0].residual, "Residual 0.8 dB / gate 1.0 dB");
    CHECK(j.rows[0].reason.empty());
    CHECK(j.badge == TierKind::Matched);
    return 0;
}

// Spec 2.2: CLOSE misses its gate and passes the gate one step lower.
int test_close_drops_the_whole_result_one_step() {
    const auto j = judge_features(report(tmc::Mode::Isolated, tmc::Tier::Matched,
                                         {{"spectrum", "dB", 0.4f, 1.0f, true, ""},
                                          {"harmonics_h2_h7", "dB", 2.6f, 2.0f, false,
                                           "Distortion: residual 2.6 dB - beyond what the model reached"}}));
    CHECK_EQ_STR(j.rows[1].chip, "CLOSE");
    CHECK_EQ_STR(j.rows[1].reason, "Distortion: residual 2.6 dB - beyond what the model reached");  // verbatim
    CHECK(j.badge == TierKind::Approximate);
    CHECK(j.below_approximate == 0);
    return 0;
}

int test_beyond_makes_the_result_not_reached() {
    const auto j = judge_features(report(tmc::Mode::Isolated, tmc::Tier::Matched,
                                         {{"harmonics_h2_h7", "dB", 3.4f, 2.0f, false, ""}}));
    CHECK_EQ_STR(j.rows[0].chip, "BEYOND");
    CHECK(j.badge == TierKind::NotReached);
    CHECK(j.below_approximate == 1);
    // No reason from the analyzer: the window's own third form, with the tier.
    CHECK_EQ_STR(j.rows[0].reason, "Harmonics H2 to H7: residual 3.4 dB, gate 2.0 dB for Matched");
    return 0;
}

// Spec 2.2: Mix has no CLOSE, Approximate is its lowest tier.
int test_mix_has_no_close() {
    const auto j = judge_features(report(tmc::Mode::Mix, tmc::Tier::Approximate,
                                         {{"spectrum", "dB", 1.7f, 1.5f, false, ""}}));
    CHECK_EQ_STR(j.rows[0].chip, "BEYOND");
    CHECK(j.badge == TierKind::NotReached);
    return 0;
}

int test_capture_gates_and_esr() {
    // Exact capture: ESR <= 0.02 held out; a spectrum at 0.9 dB passes Matched only.
    const auto j = judge_features(report(tmc::Mode::Capture, tmc::Tier::Exact,
                                         {{"esr", "ratio", 0.015f, 0.02f, true, ""},
                                          {"spectrum", "dB", 0.9f, 0.5f, false, ""}}));
    CHECK_EQ_STR(j.rows[0].chip, "WITHIN");
    CHECK_EQ_STR(j.rows[0].residual, "Residual 0.015 / gate 0.020");  // three decimals, no unit word
    CHECK_EQ_STR(j.rows[1].chip, "CLOSE");
    CHECK(j.badge == TierKind::Matched);
    // ESR has no lower gate: a miss is BEYOND.
    const auto k = judge_features(report(tmc::Mode::Capture, tmc::Tier::Exact, {{"esr", "ratio", 0.05f, 0.02f, false, ""}}));
    CHECK_EQ_STR(k.rows[0].chip, "BEYOND");
    CHECK(k.badge == TierKind::NotReached);
    return 0;
}

// The window never shows a better word than the measurement.
int test_never_a_better_word_than_the_measurement() {
    // The analyzer said it passed, the numbers say it did not.
    const auto j = judge_features(report(tmc::Mode::Isolated, tmc::Tier::Matched,
                                         {{"spectrum", "dB", 1.4f, 1.0f, true, ""}}));
    CHECK_EQ_STR(j.rows[0].chip, "CLOSE");
    CHECK(j.badge == TierKind::Approximate);
    // The analyzer's own tier caps the badge even when every row passes.
    const auto k = judge_features(report(tmc::Mode::Isolated, tmc::Tier::NotReached,
                                         {{"spectrum", "dB", 0.4f, 1.0f, true, ""}}));
    CHECK(k.badge == TierKind::NotReached);
    // A tier above the mode's ceiling is capped to it.
    const auto m = judge_features(report(tmc::Mode::Mix, tmc::Tier::Exact, {{"spectrum", "dB", 0.4f, 1.5f, true, ""}}));
    CHECK(m.badge == TierKind::Approximate);
    return 0;
}

// A feature the window has no gate table for can only be WITHIN or BEYOND.
int test_an_unknown_feature_is_never_close() {
    const auto j = judge_features(report(tmc::Mode::Isolated, tmc::Tier::Matched,
                                         {{"warmth_index", "ratio", 0.9f, 0.5f, false, ""}}));
    CHECK_EQ_STR(j.rows[0].name, "Warmth index");
    CHECK_EQ_STR(j.rows[0].chip, "BEYOND");
    return 0;
}

// A unit the report writes as a fraction still compares like with like.
int test_gate_scale_follows_the_reports_unit() {
    const auto j = judge_features(report(tmc::Mode::Isolated, tmc::Tier::Matched,
                                         {{"decay_10_90", "ratio", 0.18f, 0.15f, false, ""}}));
    CHECK_EQ_STR(j.rows[0].chip, "CLOSE");  // 0.18 <= 0.20 (the Approximate gate, scaled)
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_badge_words_and_names();
    rc |= test_a_row_within_its_gate_is_within();
    rc |= test_close_drops_the_whole_result_one_step();
    rc |= test_beyond_makes_the_result_not_reached();
    rc |= test_mix_has_no_close();
    rc |= test_capture_gates_and_esr();
    rc |= test_never_a_better_word_than_the_measurement();
    rc |= test_an_unknown_feature_is_never_close();
    rc |= test_gate_scale_follows_the_reports_unit();
    if (!rc) std::puts("ui_tone_match neural features: ok");
    return rc;
}
