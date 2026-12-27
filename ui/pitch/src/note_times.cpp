// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_pitch/note_times.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace sonora::ui_pitch {
namespace {

constexpr double kShortestNoteSeconds = 0.040;
constexpr double kShortestGapSeconds = 0.010;
constexpr int kHalvings = 24;  // to a frame over any move the wire allows

bool note_fits(const api::TuneNote& t, const TimeRoom& room) {
    const int64_t from = api::tune_heard_start(t), to = api::tune_heard_end(t);
    const int64_t sung = int64_t(t.end - t.start), heard = to - from;
    if (from < 0 || to > int64_t(room.length)) return false;
    // There is no audio past the region to fill the hole.
    if (t.start == 0 && t.move_start != 0) return false;
    if (t.end == room.length && t.move_end != 0) return false;
    if (std::abs(t.move_start) > api::kTuneMoveMax || std::abs(t.move_end) > api::kTuneMoveMax) {
        return false;
    }
    if (heard == sung) return true;
    const auto shortest = std::min(sung, int64_t(kShortestNoteSeconds * room.rate));
    return heard >= shortest && heard * kMostStretch >= sung && heard <= sung * kMostStretch;
}

bool pair_fits(const api::TuneNote& a, const api::TuneNote& b, const TimeRoom& room) {
    const int64_t sung = int64_t(b.start) - int64_t(a.end);
    const int64_t heard = api::tune_heard_start(b) - api::tune_heard_end(a);
    if (sung == 0) return heard == 0;
    return heard >= std::min(sung, std::max<int64_t>(1, int64_t(kShortestGapSeconds * room.rate)));
}

int32_t towards(int32_t from, int64_t to, double share) {
    return from + int32_t(std::llround(share * double(to - from)));
}

}  // namespace

std::vector<EditNote> with_moves(std::vector<EditNote> notes, const std::vector<TimeMove>& moves,
                                 double share) {
    std::vector<char> chosen(notes.size(), 0);
    for (const TimeMove& m : moves) {
        const auto i = std::size_t(m.note);
        api::TuneNote& t = notes[i].tune;
        t.move_start = towards(t.move_start, m.start, share);
        t.move_end = towards(t.move_end, m.end, share);
        chosen[i] = 1;
    }
    for (std::size_t i = 1; i < notes.size(); ++i) {
        api::TuneNote &a = notes[i - 1].tune, &b = notes[i].tune;
        if (a.end != b.start) continue;
        // Where a note starts is what is heard as its time, so it wins.
        if (chosen[i]) a.move_end = b.move_start;
        else if (chosen[i - 1]) b.move_start = a.move_end;
    }
    return notes;
}

bool times_fit(const std::vector<EditNote>& notes, const TimeRoom& room) {
    for (std::size_t i = 0; i < notes.size(); ++i) {
        if (!note_fits(notes[i].tune, room)) return false;
        if (i > 0 && !pair_fits(notes[i - 1].tune, notes[i].tune, room)) return false;
    }
    return true;
}

double largest_share(const std::vector<EditNote>& notes, const std::vector<TimeMove>& moves,
                     const TimeRoom& room) {
    if (times_fit(with_moves(notes, moves, 1.0), room)) return 1.0;
    // Every limit is a straight line in the share, so what fits is one
    // interval from 0.
    double fits = 0.0, fails = 1.0;
    for (int k = 0; k < kHalvings; ++k) {
        const double middle = 0.5 * (fits + fails);
        (times_fit(with_moves(notes, moves, middle), room) ? fits : fails) = middle;
    }
    return fits;
}

std::vector<EditNote> move_each(const std::vector<EditNote>& notes,
                                const std::vector<TimeMove>& moves, const TimeRoom& room,
                                std::size_t& clipped) {
    clipped = 0;
    std::vector<EditNote> out = with_moves(notes, moves, 1.0);
    if (times_fit(out, room)) return out;
    out = notes;
    for (const TimeMove& m : moves) {
        // A move reaches no further than the neighbours; their other edges
        // stay, so two notes either side are all that can object.
        const std::size_t first = std::size_t(std::max(0, m.note - 2));
        const std::size_t last = std::min(out.size(), std::size_t(m.note) + 3);
        const std::vector<EditNote> around(out.begin() + std::ptrdiff_t(first),
                                         out.begin() + std::ptrdiff_t(last));
        const std::vector<TimeMove> one{{m.note - int(first), m.start, m.end}};
        const double share = largest_share(around, one, room);
        if (share < 1.0) ++clipped;
        const std::vector<EditNote> moved = with_moves(around, one, share);
        std::copy(moved.begin(), moved.end(), out.begin() + std::ptrdiff_t(first));
    }
    return out;
}

}  // namespace sonora::ui_pitch
