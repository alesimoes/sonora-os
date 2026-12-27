// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip filters (TrackMix::filters, ADR-0371) the Mix strip and the
// Edit window's header write: one SetMix each, no undo step, as the fader.
#include "edit_controller.h"

namespace sonora::ui {

using namespace model;

bool EditController::track_filters(int index, TrackFilters& out, std::string& why) const {
    const Snapshot& s = snapshot();
    if (index < 0 || index >= static_cast<int>(s.edit->tracks.size())) {
        why = index < 0 ? "no track is selected" : "there is no track " + std::to_string(index + 1);
        return false;
    }
    const TrackEdit& t = *s.edit->tracks[static_cast<std::size_t>(index)];
    if (t.kind != TrackKind::Audio) {
        why = t.name + (t.kind == TrackKind::Midi ? " is a MIDI track" : " is an instrument track") +
              ": it has no strip filters";
        return false;
    }
    const TrackMix* m = s.mix.find(t.id);
    if (m == nullptr) {
        why = t.name + " has no mix settings";
        return false;
    }
    out = m->filters;
    return true;
}

bool EditController::set_track_filters(int index, const TrackFilters& filters, std::string& why) {
    TrackFilters now;
    if (!track_filters(index, now, why)) return false;
    const TrackFilters next = clamp_track_filters(filters);
    if (next == now) return true;
    // Its freeze has them printed in, and plays past the strip's.
    if (refuses_frozen(index, "changed", why)) return false;
    const Snapshot& s = snapshot();
    TrackMix m = *s.mix.find(s.edit->tracks[static_cast<std::size_t>(index)]->id);
    m.filters = next;
    return submit(SetMix{m}, why);
}

bool EditController::toggle_track_filter(int index, bool high_pass, std::string& why) {
    TrackFilters f;
    if (!track_filters(index, f, why)) return false;
    TrackFilter& one = high_pass ? f.hp : f.lp;
    one.enabled = !one.enabled;
    return set_track_filters(index, f, why);
}

}  // namespace sonora::ui
