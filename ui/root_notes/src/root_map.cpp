// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_root_notes/root_map.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace sonora::ui_root_notes {

namespace {
bool in_range(double hz) { return hz >= kLowestHz && hz <= kHighestHz; }
}  // namespace

int semitone_of(double hz) { return int(std::lround(12.0 * std::log2(hz / 440.0))); }
double semitone_hz(int semitone) { return 440.0 * std::exp2(double(semitone) / 12.0); }

void RootMap::set(std::vector<MapNote> notes) {
    std::stable_sort(notes.begin(), notes.end(), [](const MapNote& a, const MapNote& b) { return a.start < b.start; });
    notes_.clear();
    for (const MapNote& n : notes) {
        if (n.start < 0 || n.end <= n.start || !in_range(n.hz)) continue;
        if (!notes_.empty() && notes_.back().end > n.start) continue;
        notes_.push_back(n);
    }
}

void RootMap::set_found(const std::vector<pitch::RootNote>& found) {
    std::vector<MapNote> notes;
    for (const pitch::RootNote& f : found) {
        MapNote n;
        n.start = f.start;
        n.end = f.end;
        n.hz = f.hz;
        n.confidence = f.confidence;
        notes.push_back(n);
    }
    set(std::move(notes));
}

std::size_t RootMap::sounding() const {
    return std::size_t(std::count_if(notes_.begin(), notes_.end(), [](const MapNote& n) { return !n.muted; }));
}

void RootMap::select(std::size_t i, bool extend) {
    if (i >= notes_.size()) return;
    const bool was = notes_[i].selected;
    if (!extend) clear_selection();
    notes_[i].selected = extend ? !was : true;
}

void RootMap::select_all() {
    for (MapNote& n : notes_) n.selected = true;
}

void RootMap::clear_selection() {
    for (MapNote& n : notes_) n.selected = false;
}

bool RootMap::any_selected() const {
    return std::any_of(notes_.begin(), notes_.end(), [](const MapNote& n) { return n.selected; });
}

bool RootMap::toggle_mute() {
    if (!any_selected()) return false;
    // Mixed: mute them all, so the second press brings them all back.
    const bool mute = std::any_of(notes_.begin(), notes_.end(), [](const MapNote& n) { return n.selected && !n.muted; });
    for (MapNote& n : notes_)
        if (n.selected) n.muted = mute, n.edited = true;
    return true;
}

bool RootMap::delete_selected() {
    const std::size_t before = notes_.size();
    notes_.erase(std::remove_if(notes_.begin(), notes_.end(), [](const MapNote& n) { return n.selected; }), notes_.end());
    return notes_.size() != before;
}

bool RootMap::shift_selected(int semitones) {
    const double ratio = std::exp2(double(semitones) / 12.0);
    if (semitones == 0 || !any_selected()) return false;
    for (const MapNote& n : notes_)
        if (n.selected && !in_range(n.hz * ratio)) return false;
    for (MapNote& n : notes_)
        if (n.selected) n.hz *= ratio, n.edited = true;
    return true;
}

bool RootMap::set_span(std::size_t i, std::int64_t start, std::int64_t end) {
    if (i >= notes_.size()) return false;
    start = std::max(start, i == 0 ? std::int64_t(0) : notes_[i - 1].end);
    if (i + 1 < notes_.size()) end = std::min(end, notes_[i + 1].start);
    MapNote& n = notes_[i];
    if (end <= start || (start == n.start && end == n.end)) return false;
    n.start = start;
    n.end = end;
    n.edited = true;
    return true;
}

bool RootMap::add(std::int64_t at, std::int64_t length, double hz) {
    if (at < 0 || length <= 0 || !in_range(hz)) return false;
    const auto next = std::find_if(notes_.begin(), notes_.end(), [at](const MapNote& n) { return n.end > at; });
    if (next != notes_.end() && next->start <= at) return false;
    MapNote n;
    n.start = at;
    n.end = next == notes_.end() ? at + length : std::min(at + length, next->start);
    n.hz = hz;
    n.edited = true;
    clear_selection();
    n.selected = true;
    notes_.insert(next, n);
    return true;
}

}  // namespace sonora::ui_root_notes
