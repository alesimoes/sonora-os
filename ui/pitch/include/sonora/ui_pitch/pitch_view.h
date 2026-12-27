// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pitch editor's picture, in pixels: a bar per note over a piano ruler,
// where and when it will be heard (ADR-0398: a moved note is drawn moved),
// the sung curve and the curve that will sound, one row per semitone, time
// across. Computed here so the panel only draws, and so a press is resolved to
// a note (hit_test) the same way in a test as on screen.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/ui_pitch/pitch_editor_model.h"

namespace sonora::ui_pitch {

struct PitchViewport {
    double width = 0.0;   // pixels
    double height = 0.0;
    uint64_t frame_from = 0;  // analysed frames shown, [from, to)
    uint64_t frame_to = 0;
    double cents_low = 0.0;   // bottom edge, cents from A4, on a semitone boundary
    double cents_high = 0.0;  // top edge
};

// Which part of the take is across the roll.
class TimeWindow {
public:
    // A new take: its first kFirstSeconds, or all of a shorter one.
    void reset(uint64_t length, uint32_t rate);
    void zoom(int steps);           // positive is closer, about the middle
    void scroll(double fraction);   // of what is shown; positive is later
    void show_all();
    uint64_t from() const { return from_; }
    uint64_t to() const { return from_ + span_; }

    static constexpr double kFirstSeconds = 12.0;
    static constexpr double kMinSeconds = 1.0;

private:
    void set(double from, double span);
    uint64_t length_ = 0;
    uint64_t shortest_ = 0;
    uint64_t from_ = 0;
    uint64_t span_ = 0;
};

// Every note's sung and edited pitch with three semitones above and below, one
// octave at least, so the rows do not move while the take is scrolled.
PitchViewport fit_viewport(const PitchEditorModel& model, double width, double height,
                           const TimeWindow& time);

double x_of_frame(const PitchViewport& v, double frame);
double frame_of_x(const PitchViewport& v, double x);
double y_of_cents(const PitchViewport& v, double cents);
// Cents per pixel down the view: what a vertical drag of `dy` pixels means.
double cents_of_dy(const PitchViewport& v, double dy);

struct NoteBlob {
    int index = 0;
    double x = 0.0, y = 0.0, w = 0.0, h = 0.0;  // the note as it will sound
    double origin_y = 0.0;                      // where it was sung
    double origin_x = 0.0, origin_w = 0.0;      // and when
    bool moved = false;                         // sounds elsewhere than sung
    bool edited = false;
    bool selected = false;
    std::string label;                          // "E3 +12"
};

// The notes inside the viewport.
std::vector<NoteBlob> note_blobs(const PitchEditorModel& model, const PitchViewport& v);

// x0, y0, x1, y1, ... one polyline for each voiced stretch.
using Curves = std::vector<std::vector<double>>;
Curves sung_curves(const PitchEditorModel& model, const PitchViewport& v);
// From target_contour(); empty when there is none to show.
Curves result_curves(const PitchEditorModel& model, const PitchViewport& v);

// The note under (x, y), or -1. A bar is at least kMinHitPixels tall and wide
// for the pointer, and the nearest centre wins where two are in reach.
inline constexpr double kMinHitPixels = 10.0;
int hit_test(const std::vector<NoteBlob>& blobs, double x, double y);

// What a sideways drag from `x` holds: an edge of a bar wide enough to have
// a middle, else the whole note.
inline constexpr double kEdgePixels = 6.0;
NotePart part_at(const NoteBlob& blob, double x);

// A proposed place (TimeProposal): the bar's outline there, and the tag under
// the note that says how far and refuses it.
struct ProposalMark {
    int note = 0;
    double x = 0.0, y = 0.0, w = 0.0, h = 0.0;
    bool accepted = true;
    std::string label;  // "+35 ms"
};
std::vector<ProposalMark> proposal_marks(const PitchEditorModel& model, const PitchViewport& v);

// Every note a box from (x0, y0) to (x1, y1) touches.
std::vector<int> blobs_in_box(const std::vector<NoteBlob>& blobs, double x0, double y0, double x1,
                              double y1);

struct RulerRow {
    double y = 0.0, h = 0.0;
    std::string name;  // "C4" on every C, empty otherwise
    bool black = false;
};
std::vector<RulerRow> ruler_rows(const PitchViewport& v);

// "A4", "C#3": the equal-tempered note nearest `cents` from A4.
std::string note_name(double cents);
// "+12", "-7", "0": cents off that note.
std::string cents_off_label(double cents);
std::string key_name(int key);  // 0 = C
std::string scale_name(pitch::Scale scale);

}  // namespace sonora::ui_pitch
