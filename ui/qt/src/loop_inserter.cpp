// SPDX-License-Identifier: GPL-3.0-or-later
#include "loop_inserter.h"

#include <cmath>

#include "edit_controller.h"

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
    return true;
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
            hooks_.held("\"" + pending_.name + "\" is " + std::to_string(static_cast<int>(std::lround(pending_.bpm))) +
                        " bpm and the session " + std::to_string(static_cast<int>(std::lround(session))) +
                        ": it was inserted at its own tempo, not stretched.");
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
