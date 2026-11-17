// SPDX-License-Identifier: GPL-3.0-or-later
#include "loop_inserter.h"

#include <cmath>
#include <cstdint>
#include <sstream>
#include <unordered_set>

#include "edit_controller.h"
#include "sonora/ui_elastic/elastic_command.h"

namespace sonora::ui {

bool ImportLoopInserter::insert(const loops::LoopEntry& entry, int track_index, std::uint64_t) {
    refusal_.clear();
    if (hooks_.recording && hooks_.recording()) {
        refusal_ = "Stop recording first: converting a loop while a take is written risks dropouts in it.";
        return false;
    }
    if (busy()) {
        refusal_ = "Another loop is still being inserted.";
        return false;
    }
    const std::string folder = hooks_.session_folder ? hooks_.session_folder() : std::string();
    std::string why;
    if (!importer_.start({entry.path}, folder, true, why, track_index)) {
        refusal_ = "\"" + entry.name + "\" was not inserted: " + why;
        return false;
    }
    pending_ = entry;
    target_track_ = track_index;
    ids_before_.clear();
    const auto& tracks = ctl_.snapshot().edit->tracks;
    if (track_index >= 0 && static_cast<std::size_t>(track_index) < tracks.size()) {
        if (const model::Playlist* p = model::active_playlist(tracks[track_index].get())) {
            for (const model::Region& r : p->regions) ids_before_.push_back(r.id);
        }
    }
    return true;
}

std::string ImportLoopInserter::stretch_inserted(double ratio) {
    const auto& tracks = ctl_.snapshot().edit->tracks;
    const int index = target_track_ >= 0 ? target_track_ : static_cast<int>(tracks.size()) - 1;
    if (index < 0 || static_cast<std::size_t>(index) >= tracks.size()) return "the inserted region was not found.";
    const model::Playlist* p = model::active_playlist(tracks[index].get());
    if (p == nullptr) return "the inserted region was not found.";
    const std::unordered_set<model::Id> before(ids_before_.begin(), ids_before_.end());
    const model::Region* placed = nullptr;
    for (const model::Region& r : p->regions) {
        if (before.count(r.id) == 0) placed = &r;
    }
    if (placed == nullptr) return "the inserted region was not found.";
    EditController& ctl = ctl_;
    ctl.select_region(placed->id);
    std::ostringstream words;
    words.precision(8);
    words << "elastic ratio " << ratio << " rhythmic";
    ElasticDeps deps;
    deps.send = hooks_.stretch_send;
    const std::vector<std::string>* caps = hooks_.capabilities ? hooks_.capabilities() : nullptr;
    deps.capabilities = caps;
    std::string why;
    if (!elastic_command(ctl, deps, words.str(), why)) return why;
    return std::string();
}

bool ImportLoopInserter::poll() {
    const auto state = importer_.state();
    if (state == AudioImporter::State::Running || state == AudioImporter::State::Idle) return false;
    std::string why;
    if (state == AudioImporter::State::Done) {
        if (!importer_.commit(hooks_.session_folder ? hooks_.session_folder() : std::string(), why)) {
            if (hooks_.held) hooks_.held("\"" + pending_.name + "\" was not inserted: " + why);
            return true;
        }
        const double session = hooks_.session_bpm ? hooks_.session_bpm() : 0.0;
        if (session > 0.0 && pending_.bpm > 0.0 && std::fabs(session / pending_.bpm - 1.0) > 0.005 &&
            hooks_.held) {
            const std::string name = "\"" + pending_.name + "\"";
            const std::string tempos = std::to_string(static_cast<int>(std::lround(pending_.bpm))) +
                                       " bpm and the session " +
                                       std::to_string(static_cast<int>(std::lround(session)));
            if (!hooks_.stretch_send) {
                hooks_.held(name + " is " + tempos + ": it was inserted at its own tempo, not stretched.");
            } else {
                const std::string refused = stretch_inserted(pending_.bpm / session);
                if (refused.empty()) {
                    hooks_.held(name + " is " + tempos + ": stretching it to the session tempo. "
                                "Undo takes the stretch back first, then Insert Loop.");
                } else {
                    hooks_.held(name + " is " + tempos + " and stayed at its own tempo: " + refused);
                }
            }
        }
        return true;
    }
    const std::string failure = importer_.failure();
    importer_.reset();
    if (state == AudioImporter::State::Failed && hooks_.held) {
        hooks_.held(failure.empty() ? "\"" + pending_.name + "\" was not inserted." : failure);
    }
    return true;
}

}  // namespace sonora::ui
