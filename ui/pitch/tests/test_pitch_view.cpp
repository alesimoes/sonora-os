// SPDX-License-Identifier: GPL-3.0-or-later
//
// The roll's geometry: the time window, bars, the sung and resulting curves,
// hit testing, the ruler and the names.
#include "sonora/ui_pitch/pitch_view.h"

#include "pitch_test_support.h"

using namespace sonora;
using namespace sonora::ui_pitch;
using namespace pitchtest;

namespace {

int test_time_window() {
    TimeWindow t;
    t.reset(60 * kRate, kRate);
    CHECK(t.from() == 0 && t.to() == 12 * kRate);
    t.scroll(0.5);
    CHECK(t.from() == 6 * kRate && t.to() == 18 * kRate);
    t.scroll(100.0);
    CHECK(t.to() == 60 * kRate && t.from() == 48 * kRate);
    t.scroll(-100.0);
    CHECK(t.from() == 0);
    t.zoom(50);
    CHECK(t.to() - t.from() == kRate);  // a second at the closest
    t.show_all();
    CHECK(t.from() == 0 && t.to() == 60 * kRate);
    t.zoom(-3);
    CHECK(t.to() == 60 * kRate);
    t.reset(kRate / 2, kRate);
    t.zoom(4);
    CHECK(t.from() == 0 && t.to() == kRate / 2);
    return 0;
}

int test_bars_and_hits() {
    PitchEditorModel m;
    CHECK(open_three(m));
    TimeWindow t;
    t.reset(144000, kRate);
    const PitchViewport v = fit_viewport(m, 720.0, 360.0, t);
    CHECK(v.cents_high - v.cents_low >= 1200.0);
    std::vector<NoteBlob> blobs = note_blobs(m, v);
    CHECK(blobs.size() == 3 && !blobs[0].moved && !blobs[0].edited);
    CHECK(std::fabs(blobs[1].x - 240.0) < 1e-9 && std::fabs(blobs[1].w - 120.0) < 1e-9);
    CHECK(blobs[1].label == "C4 -35");
    CHECK(hit_test(blobs, blobs[2].x + 5, blobs[2].y + 2) == 2);
    CHECK(hit_test(blobs, 1.0, 1.0) == -1);
    CHECK(std::fabs(frame_of_x(v, x_of_frame(v, 60000.0)) - 60000.0) < 1e-6);

    std::string why;
    CHECK(m.select(1) && m.correct_all(why));
    blobs = note_blobs(m, v);
    CHECK(blobs[1].moved && blobs[1].edited && blobs[1].selected && blobs[1].label == "C4 0");
    CHECK(blobs[1].y < blobs[1].origin_y);  // pulled up

    // Only what is on screen is drawn.
    t.zoom(10);
    t.scroll(-10.0);
    CHECK(note_blobs(m, fit_viewport(m, 720.0, 360.0, t)).size() == 1);
    return 0;
}

int test_curves() {
    PitchEditorModel m;
    CHECK(open_three(m));
    TimeWindow t;
    t.reset(144000, kRate);
    const PitchViewport v = fit_viewport(m, 720.0, 360.0, t);
    const Curves sung = sung_curves(m, v);
    CHECK(sung.size() == 2);  // the first two notes touch, then a gap
    CHECK(result_curves(m, v).empty());  // nothing edited: no second line
    std::string why;
    CHECK(m.correct_all(why));
    const Curves result = result_curves(m, v);
    CHECK(result.size() == 2);
    CHECK(std::fabs(result[0][1] - y_of_cents(v, -1200.0)) < 1e-6);

    // A refused preview draws nothing and says why.
    m.set_target_fn([](const pitch::VoiceAnalysis&, const api::TuneSpec&, pitch::TargetContour&,
                       std::string& w) {
        w = "too far";
        return false;
    });
    CHECK(m.correct_all(why));
    CHECK(result_curves(m, v).empty() && m.preview_problem() == "too far");
    return 0;
}

int test_ruler_and_names() {
    PitchEditorModel m;
    CHECK(open_three(m));
    TimeWindow t;
    t.reset(144000, kRate);
    const PitchViewport v = fit_viewport(m, 720.0, 360.0, t);
    const std::vector<RulerRow> rows = ruler_rows(v);
    CHECK(rows.size() == std::size_t((v.cents_high - v.cents_low) / 100.0));
    CHECK(note_name(0.0) == "A4" && note_name(-900.0) == "C4" && cents_off_label(12.0) == "+12");
    CHECK(key_name(1) == "C#" && scale_name(pitch::Scale::NaturalMinor) == "Natural minor");
    CHECK(std::fabs(cents_of_dy(v, -360.0) - (v.cents_high - v.cents_low)) < 1e-9);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_time_window();
    failed += test_bars_and_hits();
    failed += test_curves();
    failed += test_ruler_and_names();
    if (failed == 0) std::printf("ui_pitch_view: ok\n");
    return failed == 0 ? 0 : 1;
}
