// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/record_arm.h"

namespace sonora::model {

bool may_record_arm(const Snapshot& document, std::size_t track, std::string& why) {
    const auto& tracks = document.edit->tracks;
    if (track >= tracks.size()) return true;
    const TrackEdit& t = *tracks[track];
    if (t.kind != TrackKind::Audio) {
        why = "\"" + t.name + "\" is a " + (t.kind == TrackKind::Midi ? "MIDI" : "instrument") +
              " track; this version records audio only";
        return false;
    }
    const TrackMix* m = document.mix.find(t.id);
    if (m != nullptr && m->record_safe) {
        why = "\"" + t.name + "\" is record-safe; take Record Safe off to arm it";
        return false;
    }
    return true;
}

}  // namespace sonora::model
