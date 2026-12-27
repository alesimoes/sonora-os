// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_pitch/pitch_view.h"

#include <algorithm>
#include <cmath>

namespace sonora::ui_pitch {
namespace {

constexpr const char* kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

long nearest_midi(double cents) { return 69 + std::lround(cents / 100.0); }

double row_height(const PitchViewport& v) {
    const double span = v.cents_high - v.cents_low;
    return span > 0.0 ? 100.0 * v.height / span : 0.0;
}

// The voiced stretches of one per-frame curve, thinned to about a point a
// pixel so a long take costs no more to draw than a short one.
template <typename Voiced, typename Cents>
Curves curves(const PitchViewport& v, const pitch::TimeMap& times, std::size_t frames,
              std::size_t hop, Voiced voiced, Cents cents) {
    Curves out;
    if (hop == 0 || v.width <= 0.0 || v.frame_to <= v.frame_from) return out;
    const auto frame_heard = [&](uint64_t at) {
        return std::size_t(std::max(0.0, times.sung_at(double(at)))) / hop;
    };
    const std::size_t first = frame_heard(v.frame_from);
    const std::size_t last = std::min(frames, frame_heard(v.frame_to) + 1);
    const std::size_t step =
        std::max<std::size_t>(1, (last > first ? last - first : 0) / std::size_t(v.width));
    std::vector<double> line;
    const auto close = [&] {
        if (line.size() >= 4) out.push_back(line);
        line.clear();
    };
    for (std::size_t i = first; i < last; i += step) {
        if (!voiced(i)) {
            close();
            continue;
        }
        line.push_back(x_of_frame(v, times.heard_at(double(i * hop))));
        line.push_back(y_of_cents(v, cents(i)));
    }
    close();
    return out;
}

}  // namespace

void TimeWindow::reset(uint64_t length, uint32_t rate) {
    length_ = length;
    shortest_ = std::min<uint64_t>(length, uint64_t(kMinSeconds * rate));
    from_ = 0;
    span_ = std::min<uint64_t>(length, uint64_t(kFirstSeconds * rate));
}

void TimeWindow::set(double from, double span) {
    span = std::clamp(span, double(shortest_), double(length_));
    span_ = uint64_t(std::llround(span));
    from_ = uint64_t(std::llround(std::clamp(from, 0.0, double(length_ - span_))));
}

void TimeWindow::zoom(int steps) {
    const double span = double(span_) / std::pow(1.6, double(steps));
    const double middle = double(from_) + double(span_) / 2.0;
    set(middle - std::clamp(span, double(shortest_), double(length_)) / 2.0, span);
}

void TimeWindow::scroll(double fraction) {
    set(double(from_) + fraction * double(span_), double(span_));
}

void TimeWindow::show_all() { set(0.0, double(length_)); }

PitchViewport fit_viewport(const PitchEditorModel& model, double width, double height,
                           const TimeWindow& time) {
    PitchViewport v;
    v.width = width;
    v.height = height;
    v.frame_from = time.from();
    v.frame_to = time.to();
    double lo = 0.0, hi = 0.0;
    for (std::size_t i = 0; i < model.size(); ++i) {
        const double sung = model.note(i).sung_cents, now = sounding_cents(model.note(i));
        const double a = std::min(sung, now), b = std::max(sung, now);
        if (i == 0 || a < lo) lo = a;
        if (i == 0 || b > hi) hi = b;
    }
    // Row boundaries sit half a semitone either side of a note's centre.
    lo = 100.0 * (std::round(lo / 100.0) - 3.0) - 50.0;
    hi = 100.0 * (std::round(hi / 100.0) + 3.0) + 50.0;
    if (hi - lo < 1200.0) {
        const double grow = std::ceil((1200.0 - (hi - lo)) / 200.0) * 100.0;
        lo -= grow;
        hi += grow;
    }
    v.cents_low = lo;
    v.cents_high = hi;
    return v;
}

double x_of_frame(const PitchViewport& v, double frame) {
    const double span = double(v.frame_to) - double(v.frame_from);
    return span > 0.0 ? (frame - double(v.frame_from)) * v.width / span : 0.0;
}

double frame_of_x(const PitchViewport& v, double x) {
    const double span = double(v.frame_to) - double(v.frame_from);
    return v.width > 0.0 ? double(v.frame_from) + x * span / v.width : 0.0;
}

double y_of_cents(const PitchViewport& v, double cents) {
    const double span = v.cents_high - v.cents_low;
    return span > 0.0 ? (v.cents_high - cents) * v.height / span : 0.0;
}

double cents_of_dy(const PitchViewport& v, double dy) {
    return v.height > 0.0 ? -dy * (v.cents_high - v.cents_low) / v.height : 0.0;
}

std::vector<NoteBlob> note_blobs(const PitchEditorModel& model, const PitchViewport& v) {
    std::vector<NoteBlob> out;
    const double row = row_height(v);
    for (std::size_t i = 0; i < model.size(); ++i) {
        const EditNote& n = model.note(i);
        const double from = double(api::tune_heard_start(n.tune));
        const double to = double(api::tune_heard_end(n.tune));
        if (to <= double(v.frame_from) || from >= double(v.frame_to)) continue;
        const double sounds = sounding_cents(n);
        NoteBlob b;
        b.index = int(i);
        b.x = x_of_frame(v, from);
        b.w = std::max(1.0, x_of_frame(v, to) - b.x);
        b.origin_x = x_of_frame(v, double(n.tune.start));
        b.origin_w = std::max(1.0, x_of_frame(v, double(n.tune.end)) - b.origin_x);
        b.h = 0.8 * row;
        b.y = y_of_cents(v, sounds) - b.h / 2.0;
        b.origin_y = y_of_cents(v, n.sung_cents) - b.h / 2.0;
        b.moved = std::fabs(sounds - n.sung_cents) >= 0.5 || api::tune_moved(n.tune);
        b.edited = changes_sound(n.tune);
        b.selected = model.is_selected(int(i));
        b.label = note_name(sounds) + " " + cents_off_label(sounds);
        out.push_back(std::move(b));
    }
    return out;
}

Curves sung_curves(const PitchEditorModel& model, const PitchViewport& v) {
    const pitch::Contour& c = model.analysis().contour;
    return curves(
        v, model.time_map(), c.frames.size(), c.hop, [&](std::size_t i) { return c.frames[i].voiced; },
        [&](std::size_t i) { return double(c.frames[i].cents); });
}

Curves result_curves(const PitchEditorModel& model, const PitchViewport& v) {
    const pitch::TargetContour* t = model.target();
    if (t == nullptr) return {};
    return curves(
        v, model.time_map(), std::min(t->target_cents.size(), t->voiced.size()), t->hop,
        [&](std::size_t i) { return t->voiced[i] != 0; },
        [&](std::size_t i) { return double(t->target_cents[i]); });
}

int hit_test(const std::vector<NoteBlob>& blobs, double x, double y) {
    int best = -1;
    double best_distance = 0.0;
    for (const NoteBlob& b : blobs) {
        const double cx = b.x + b.w / 2.0, cy = b.y + b.h / 2.0;
        const double half_w = std::max(b.w, kMinHitPixels) / 2.0;
        const double half_h = std::max(b.h, kMinHitPixels) / 2.0;
        if (std::fabs(x - cx) > half_w || std::fabs(y - cy) > half_h) continue;
        const double distance = std::hypot((x - cx) / half_w, (y - cy) / half_h);
        if (best < 0 || distance < best_distance) {
            best = b.index;
            best_distance = distance;
        }
    }
    return best;
}

NotePart part_at(const NoteBlob& blob, double x) {
    if (blob.w < 4.0 * kEdgePixels) return NotePart::Body;
    if (x < blob.x + kEdgePixels) return NotePart::Start;
    if (x > blob.x + blob.w - kEdgePixels) return NotePart::End;
    return NotePart::Body;
}

std::vector<ProposalMark> proposal_marks(const PitchEditorModel& model, const PitchViewport& v) {
    std::vector<ProposalMark> out;
    const double h = 0.8 * row_height(v);
    const double rate = double(std::max<uint32_t>(1, model.analysis().contour.rate));
    for (const TimeProposal& p : model.proposals()) {
        const EditNote& n = model.note(std::size_t(p.note));
        const double shift = double(p.shift) * model.timing_amount() / 100.0;
        const double from = double(api::tune_heard_start(n.tune)) + shift;
        const double to = double(api::tune_heard_end(n.tune)) + shift;
        if (to <= double(v.frame_from) || from >= double(v.frame_to)) continue;
        ProposalMark m;
        m.note = p.note;
        m.x = x_of_frame(v, from);
        m.w = std::max(1.0, x_of_frame(v, to) - m.x);
        m.h = h;
        m.y = y_of_cents(v, sounding_cents(n)) - h / 2.0;
        m.accepted = p.accepted;
        const long ms = std::lround(1000.0 * shift / rate);
        m.label = (ms > 0 ? "+" : "") + std::to_string(ms) + " ms";
        out.push_back(std::move(m));
    }
    return out;
}

std::vector<int> blobs_in_box(const std::vector<NoteBlob>& blobs, double x0, double y0, double x1,
                              double y1) {
    std::vector<int> out;
    const double left = std::min(x0, x1), right = std::max(x0, x1);
    const double top = std::min(y0, y1), bottom = std::max(y0, y1);
    for (const NoteBlob& b : blobs) {
        if (b.x <= right && b.x + b.w >= left && b.y <= bottom && b.y + b.h >= top) {
            out.push_back(b.index);
        }
    }
    return out;
}

std::vector<RulerRow> ruler_rows(const PitchViewport& v) {
    std::vector<RulerRow> out;
    const double row = row_height(v);
    if (row <= 0.0) return out;
    // The rows' centres are whole semitones: cents_low is a boundary.
    for (double c = v.cents_high - 50.0; c > v.cents_low; c -= 100.0) {
        const long midi = nearest_midi(c);
        const long pc = ((midi % 12) + 12) % 12;
        RulerRow r;
        r.y = y_of_cents(v, c) - row / 2.0;
        r.h = row;
        r.black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
        if (pc == 0) r.name = note_name(c);
        out.push_back(std::move(r));
    }
    return out;
}

std::string note_name(double cents) {
    const long midi = nearest_midi(cents);
    const long pc = ((midi % 12) + 12) % 12;
    const long octave = (midi - pc) / 12 - 1;
    return std::string(kNames[pc]) + std::to_string(octave);
}

std::string cents_off_label(double cents) {
    const long off = std::lround(cents - 100.0 * double(nearest_midi(cents) - 69));
    if (off == 0) return "0";
    return (off > 0 ? "+" : "") + std::to_string(off);
}

std::string key_name(int key) { return key >= 0 && key < 12 ? kNames[key] : "?"; }

std::string scale_name(pitch::Scale scale) {
    switch (scale) {
        case pitch::Scale::Chromatic: return "Chromatic";
        case pitch::Scale::Major: return "Major";
        case pitch::Scale::NaturalMinor: return "Natural minor";
        case pitch::Scale::HarmonicMinor: return "Harmonic minor";
        case pitch::Scale::MajorPentatonic: return "Major pentatonic";
        case pitch::Scale::MinorPentatonic: return "Minor pentatonic";
    }
    return "?";
}

}  // namespace sonora::ui_pitch
