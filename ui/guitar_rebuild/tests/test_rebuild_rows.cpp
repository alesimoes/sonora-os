// SPDX-License-Identifier: GPL-3.0-or-later
//
// The result rows (meters, indices, EQ, layer cards, summary), the verdict
// rule with the owner's two-answer decision, and the English and Portuguese
// words.
#include "rebuild_test_support.h"
#include "sonora/ui_guitar_rebuild/rebuild_rows.h"
#include "sonora/ui_guitar_rebuild/rebuild_verdict.h"

using namespace sonora::ui_guitar_rebuild;
using namespace sonora::ui_guitar_rebuild::test;
namespace api = sonora::api;

namespace {

int verdicts() {
    // The limit is the user's tolerance; there is no third answer.
    CHECK(region_verdict(false, -1.5, 0.0, 1.5) == Verdict::Within);
    CHECK(region_verdict(false, 1.5, 0.0, 1.5) == Verdict::Within);
    CHECK(region_verdict(false, 1.51, 0.0, 1.5) == Verdict::Beyond);
    CHECK(region_verdict(false, 2.9, 0.0, 1.5) == Verdict::Beyond);
    CHECK(region_verdict(false, 2.9, 0.0, 3.0) == Verdict::Within);   // a wider tolerance
    CHECK(region_verdict(false, 0.6, 0.0, 0.25) == Verdict::Beyond);  // and a tighter one
    // Fizz is a ceiling: under the target is fine, over it by at most the tolerance.
    CHECK(region_verdict(true, -5.0, 0.0, 1.5) == Verdict::Within);
    CHECK(region_verdict(true, 1.5, 0.0, 1.5) == Verdict::Within);
    CHECK(region_verdict(true, 1.6, 0.0, 1.5) == Verdict::Beyond);
    CHECK(region_verdict(true, 0.4, 0.0, 0.25) == Verdict::Beyond);
    CHECK(index_verdict(1.0) == Verdict::Within);
    CHECK(index_verdict(1.4) == Verdict::Beyond);
    CHECK_EQ_STR(verdict_word(Lang::En, Verdict::Within), "WITHIN");
    CHECK_EQ_STR(verdict_word(Lang::Pt, Verdict::Beyond), "FORA");
    return 0;
}

int meters_and_indices() {
    const api::RebuildProposal p = api::testing::fake_rebuild_proposal();
    const ResultInput in{p, Lang::En};
    const auto rows = meter_rows(in);
    CHECK(rows.size() == 6);
    CHECK_EQ_STR(rows[0].name, "Low");
    CHECK_EQ_STR(rows[0].range, "80-150 Hz");
    CHECK_EQ_STR(rows[3].range, "1.2-3.5k");
    CHECK_EQ_STR(rows[5].range, "5-9k ceiling");
    CHECK(rows[5].ceiling && !rows[0].ceiling);
    CHECK_EQ_STR(rows[3].now, "-12.0");
    CHECK_EQ_STR(rows[3].target, "-9.5");
    CHECK_EQ_STR(rows[3].after, "-10.6");
    CHECK(rows[3].verdict == Verdict::Within);
    CHECK_EQ_STR(rows[3].accessible,
                 "Presence, 1.2-3.5k, now -12.0 dB, target -9.5 dB, after -10.6 dB, WITHIN");
    CHECK_EQ_STR(mud_row(in).value, "+0.0 dB");
    CHECK(harsh_row(in).verdict == Verdict::Within);   // predicted equals the reference
    CHECK_EQ_STR(harsh_row(in).limit, "+1.0 dB");
    api::RebuildProposal sharp = p;
    sharp.predicted.measure.harsh_index_db = sharp.target.harsh_index_db + 1.4;
    CHECK(harsh_row(ResultInput{sharp, Lang::En}).verdict == Verdict::Beyond);
    CHECK(curve_rows(in).size() == 6);
    // The plain spectrum view: reference, yours and the difference that remains.
    const auto pts = curve_points(in);
    CHECK(pts.size() > 100 && pts.size() <= kMaxPlotPoints);   // the fine curve, thinned for drawing
    CHECK(pts.front().hz == 80.0 && pts.back().hz > 9000.0);
    for (const auto& c : pts) {
        CHECK(c.remaining_db == c.target_db - c.after_db);   // the contract's residual, not recomputed differently
        CHECK(c.remaining_db > 0.0);                          // the fake render stays under the target
    }
    CHECK_EQ_STR(curve_rows(in)[0], "Low: now -8.0, target -8.0, after -8.0");
    return 0;
}

int eq_layers_summary() {
    const api::RebuildProposal p = api::testing::fake_rebuild_proposal();
    const ResultInput in{p, Lang::En};
    const auto eq = eq_rows(in);
    CHECK(eq.size() == 4);
    CHECK_EQ_STR(eq[0], "High pass   70 Hz  -  Q 0.7");   // a pass shows no gain
    CHECK_EQ_STR(eq[1], "Bell   320 Hz  -2.5 dB  Q 1.2");
    CHECK_EQ_STR(eq[2], "Bell   3310 Hz  -1.0 dB  Q 18.0");
    const auto cards = layer_cards(in);
    CHECK(cards.size() == 2);
    CHECK_EQ_STR(cards[0].name, "Gtr Body");
    CHECK_EQ_STR(cards[0].band, "Band 110 to 950 Hz");
    CHECK_EQ_STR(cards[0].notch, "No notch");
    CHECK_EQ_STR(cards[0].drive, "Drive 6.0 dB");
    CHECK_EQ_STR(cards[0].send, "Send -14.0 dB");
    CHECK_EQ_STR(cards[0].width, "Width 100 % (no Imager)");
    CHECK_EQ_STR(cards[1].notch, "Notch 3300 Hz  -3.0 dB  Q 2.0");
    CHECK_EQ_STR(cards[1].width, "Width 120 %");
    std::string line;
    bool over = false, under = false;
    summary_line(in, line, over, under);
    CHECK_EQ_STR(line, "Loudness +0.3 LU (limit 0.5)   Low mono correlation 0.93 (min 0.80)");
    CHECK(!over && !under);
    api::RebuildProposal q = p;
    q.predicted.loudness_delta_lu = 0.7;
    q.predicted.low_mono_correlation = 0.7;
    summary_line(ResultInput{q, Lang::En}, line, over, under);
    CHECK(over && under);
    return 0;
}

int portuguese() {
    const api::RebuildProposal p = api::testing::fake_rebuild_proposal();
    const ResultInput in{p, Lang::Pt};
    CHECK_EQ_STR(meter_rows(in)[3].after, "-10,6");   // decimal comma
    CHECK_EQ_STR(layer_cards(in)[0].send, "Envio -14,0 dB");
    std::string line;
    bool over = false, under = false;
    summary_line(in, line, over, under);
    CHECK_EQ_STR(line, "Loudness +0,3 LU (limite 0,5)   Correla\xC3\xA7\xC3\xA3o mono graves 0,93 (m\xC3\xADn. 0,80)");
    RebuildModel m = ready_model(Lang::Pt);
    CHECK_EQ_STR(m.view().status, "Pronto. A an\xC3\xA1lise roda offline; sem rede.");
    FakeRebuildRunner r;
    r.outcome = proposal_outcome(p);
    run(m, r);
    CHECK(m.view().state == State::ResultMatched);   // the fake is within its tolerance
    CHECK_EQ_STR(m.view().tolerance_verdict, "Dentro da toler\xC3\xA2ncia");
    // Every key has both texts: the table matches the enum, no empty cell.
    CHECK(text_count() == static_cast<std::size_t>(Key::LegendRemaining) + 1);
    for (std::size_t k = 0; k < text_count(); ++k)
        for (Lang l : {Lang::En, Lang::Pt}) CHECK(*text(l, static_cast<Key>(k)) != '\0');
    CHECK_EQ_STR(text(Lang::En, Key::Step4), "rendering the prediction");
    CHECK_EQ_STR(text(Lang::En, Key::Title), "Guitar Rebuild");
    return 0;
}

}  // namespace

int main() {
    if (int rc = verdicts()) return rc;
    if (int rc = meters_and_indices()) return rc;
    if (int rc = eq_layers_summary()) return rc;
    if (int rc = portuguese()) return rc;
    return 0;
}
