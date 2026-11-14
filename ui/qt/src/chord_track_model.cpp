// SPDX-License-Identifier: GPL-3.0-or-later
#include "chord_track_model.h"

namespace sonora::ui {

bool ChordTrackModel::add(midi::Tick tick, std::string_view text) {
    const auto chord = midi::parse_chord(text);
    if (!chord) return false;
    push_undo();
    track_.set(tick, *chord);  // one chord per tick: set replaces
    return true;
}

bool ChordTrackModel::move(midi::Tick from, midi::Tick to) {
    const auto chord = track_.chord_at(from);
    bool exact = false;
    for (const auto& c : track_.changes()) exact = exact || c.tick == from;
    if (!chord || !exact) return false;
    if (from == to) return true;
    push_undo();
    track_.remove(from);
    track_.set(to, *chord);
    return true;
}

bool ChordTrackModel::remove(midi::Tick tick) {
    midi::ChordTrack before = track_;
    if (!track_.remove(tick)) return false;
    undo_.push_back(std::move(before));
    return true;
}

bool ChordTrackModel::rename(midi::Tick tick, std::string_view text) {
    bool exact = false;
    for (const auto& c : track_.changes()) exact = exact || c.tick == tick;
    if (!exact) return false;
    return add(tick, text);
}

std::vector<ChordRow> ChordTrackModel::rows() const {
    std::vector<ChordRow> out;
    for (const auto& c : track_.changes()) out.push_back({c.tick, midi::format_chord(c.chord)});
    return out;
}

midi::NoteList ChordTrackModel::apply_follow(const midi::NoteList& notes, midi::FollowMode mode,
                                             const midi::Chord& reference) const {
    return midi::follow_chords(notes, track_, reference, mode);
}

}  // namespace sonora::ui
