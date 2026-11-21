// SPDX-License-Identifier: GPL-3.0-or-later
#include "note_segmenter.h"

#include <algorithm>
#include <cmath>

#include "sonora/pitch/segment.h"
#include "sonora/pitch/tracker.h"

namespace sonora::analyze::vocalglue {

namespace {

constexpr double kPi = 3.14159265358979323846;

// Audible runs of x in [from, to) as segments, from a 10 ms RMS gate.
void audible_runs(const std::vector<float>& x, double rate, std::uint64_t from, std::uint64_t to,
                  std::vector<VocalNote>& out) {
    const auto block = static_cast<std::uint64_t>(std::max(1.0, rate * 0.010));
    const double gate = std::pow(10.0, kUnvoicedGateDb / 10.0);
    const auto min_len = static_cast<std::uint64_t>(rate * kUnvoicedMinMs / 1000.0);
    std::uint64_t run_start = 0;
    bool in_run = false;
    const auto close_run = [&](std::uint64_t end) {
        if (in_run && end > run_start && end - run_start >= min_len) {
            VocalNote n;
            n.start = run_start;
            n.end = end;
            n.voiced = false;
            n.midi = 0.0;
            out.push_back(n);
        }
        in_run = false;
    };
    for (std::uint64_t b = from; b < to; b += block) {
        const std::uint64_t e = std::min(to, b + block);
        double ms = 0.0;
        for (std::uint64_t i = b; i < e; ++i) ms += double(x[i]) * double(x[i]);
        ms /= double(e - b);
        if (ms > gate) {
            if (!in_run) {
                in_run = true;
                run_start = b;
            }
        } else {
            close_run(b);
        }
    }
    close_run(to);
}

}  // namespace

bool YinNoteSegmenter::segment(const MonoBuffer& vocal, NoteSegmentation& out, std::string& error) {
    out = NoteSegmentation{};
    if (vocal.samples.empty() || !(vocal.sample_rate > 0.0)) {
        error = "harmony: the vocal is empty";
        return false;
    }
    const auto rate = static_cast<std::uint32_t>(vocal.sample_rate + 0.5);
    pitch::YinTracker tracker;
    pitch::Contour contour;
    std::string why;
    if (!tracker.track(vocal.samples, rate, contour, why)) {
        error = "harmony: " + why;
        return false;
    }
    std::vector<pitch::Note> notes;
    if (!pitch::segment_notes(contour, notes, why)) {
        error = "harmony: no sung notes found (" + why + ")";
        return false;
    }
    NoteSegmentation seg;
    seg.sample_rate = vocal.sample_rate;
    const std::uint64_t total = vocal.samples.size();
    std::uint64_t cursor = 0;
    for (const pitch::Note& n : notes) {
        const std::uint64_t s = std::min<std::uint64_t>(n.start, total);
        const std::uint64_t e = std::min<std::uint64_t>(n.end, total);
        if (e <= s || s < cursor) continue;
        audible_runs(vocal.samples, vocal.sample_rate, cursor, s, seg.notes);
        VocalNote v;
        v.start = s;
        v.end = e;
        v.voiced = true;
        v.midi = std::min(127.0, std::max(0.0, 69.0 + n.median_cents / 100.0));
        seg.notes.push_back(v);
        cursor = e;
    }
    audible_runs(vocal.samples, vocal.sample_rate, cursor, total, seg.notes);
    if (!segmentation_valid(seg, error)) return false;
    out = std::move(seg);
    return true;
}

double lead_tuning_semitones(const NoteSegmentation& notes) {
    double sx = 0.0, sy = 0.0;
    for (const VocalNote& n : notes.notes) {
        if (!n.voiced) continue;
        const double w = double(n.end - n.start);
        const double d = n.midi - std::floor(n.midi + 0.5);  // -0.5..0.5
        sx += w * std::cos(2.0 * kPi * d);
        sy += w * std::sin(2.0 * kPi * d);
    }
    if (sx == 0.0 && sy == 0.0) return 0.0;
    return std::atan2(sy, sx) / (2.0 * kPi);
}

}  // namespace sonora::analyze::vocalglue
