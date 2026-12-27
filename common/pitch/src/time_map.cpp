// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/pitch/time_map.h"

#include <algorithm>
#include <utility>

namespace sonora::pitch {
namespace {

// What sounds before a note's voiced start belongs to it (a consonant), and
// so does the breath of its release: both move with it, unstretched, for as
// long as the gap to the neighbour allows.
constexpr double kLeadSeconds = 0.080;
constexpr double kTrailSeconds = 0.040;

using Anchor = TimeMap::Anchor;

double along(double x, double x0, double x1, double y0, double y1) {
    // A piece of slope 1 is a plain shift, exact in whole samples.
    if (x1 - x0 == y1 - y0) return y0 + (x - x0);
    return y0 + (x - x0) * (y1 - y0) / (x1 - x0);
}

struct Builder {
    std::vector<Anchor> anchors{{0, 0}};
    double rate = 0.0;

    void add(int64_t sung, int64_t heard) {
        if (sung == anchors.back().sung && heard == anchors.back().heard) return;
        anchors.push_back({sung, heard});
    }

    // From the last anchor to (sung, heard). `after_note` and `before_note`
    // say which ends of the gap belong to a note.
    bool gap(int64_t sung, int64_t heard, bool after_note, bool before_note) {
        const Anchor from = anchors.back();
        const int64_t s = sung - from.sung, h = heard - from.heard;
        if (s == 0 && h == 0) return true;
        if (s <= 0 || h <= 0) return false;
        const int64_t shorter = std::min(s, h);
        const int64_t trail = after_note ? std::min(int64_t(kTrailSeconds * rate), shorter / 4) : 0;
        const int64_t lead = before_note ? std::min(int64_t(kLeadSeconds * rate), shorter / 2) : 0;
        add(from.sung + trail, from.heard + trail);
        add(sung - lead, heard - lead);
        add(sung, heard);
        return true;
    }
};

}  // namespace

bool TimeMap::identity() const {
    return std::all_of(anchors_.begin(), anchors_.end(),
                       [](const Anchor& a) { return a.sung == a.heard; });
}

std::size_t TimeMap::piece_heard(double heard) const {
    const auto next = std::upper_bound(anchors_.begin(), anchors_.end(), heard,
                                       [](double v, const Anchor& a) { return v < double(a.heard); });
    const std::size_t i = std::size_t(next - anchors_.begin());
    return std::min(i == 0 ? 0 : i - 1, anchors_.size() - 2);
}

double TimeMap::sung_at(double heard) const {
    if (anchors_.size() < 2) return heard;
    const std::size_t i = piece_heard(heard);
    const Anchor &a = anchors_[i], &b = anchors_[i + 1];
    return along(heard, double(a.heard), double(b.heard), double(a.sung), double(b.sung));
}

double TimeMap::heard_at(double sung) const {
    if (anchors_.size() < 2) return sung;
    const auto next = std::upper_bound(anchors_.begin(), anchors_.end(), sung,
                                       [](double v, const Anchor& a) { return v < double(a.sung); });
    const std::size_t n = std::size_t(next - anchors_.begin());
    const std::size_t i = std::min(n == 0 ? 0 : n - 1, anchors_.size() - 2);
    const Anchor &a = anchors_[i], &b = anchors_[i + 1];
    return along(sung, double(a.sung), double(b.sung), double(a.heard), double(b.heard));
}

bool TimeMap::rigid_at(double heard) const {
    if (anchors_.size() < 2) return true;
    const std::size_t i = piece_heard(heard);
    const Anchor &a = anchors_[i], &b = anchors_[i + 1];
    return b.sung - a.sung == b.heard - a.heard;
}

TimeMap TimeMap::slice(Anchor from, Anchor to) const {
    std::vector<Anchor> out{{0, 0}};
    for (const Anchor& a : anchors_) {
        if (a.heard > from.heard && a.heard < to.heard && a.sung > from.sung && a.sung < to.sung) {
            out.push_back({a.sung - from.sung, a.heard - from.heard});
        }
    }
    out.push_back({to.sung - from.sung, to.heard - from.heard});
    return TimeMap(std::move(out));
}

bool time_map(const api::TuneSpec& notes, uint32_t rate, uint64_t length, uint64_t hold_from,
              uint64_t hold_to, TimeMap& out, std::string& why) {
    if (std::none_of(notes.notes.begin(), notes.notes.end(), api::tune_moved)) {
        out = TimeMap();
        return true;
    }
    if (!api::validate_tune_spec(notes, why)) return false;
    if (rate == 0 || hold_from > hold_to || hold_to > length) {
        why = "tune: there is no audio to move the notes in";
        return false;
    }
    Builder b;
    b.rate = double(rate);
    b.add(int64_t(hold_from), int64_t(hold_from));
    bool after_note = false;
    const auto refuse = [&why] {
        why = "tune: a note is moved past the edge of the audio; extend the region first";
        return false;
    };
    for (const api::TuneNote& n : notes.notes) {
        if (!b.gap(int64_t(n.start), api::tune_heard_start(n), after_note, true)) return refuse();
        b.add(int64_t(n.end), api::tune_heard_end(n));
        after_note = true;
    }
    if (!b.gap(int64_t(hold_to), int64_t(hold_to), after_note, false)) return refuse();
    b.add(int64_t(length), int64_t(length));
    out = TimeMap(std::move(b.anchors));
    return true;
}

}  // namespace sonora::pitch
