// SPDX-License-Identifier: GPL-3.0-or-later
//
// Insert for the loop browser (ADR-0163): the loop goes through the same
// importer as Import Audio -- converted to the session's rate and copied into
// "Audio Files/" on a worker, then placed as one Compound, so one Undo takes
// it back. On the selected audio track when there is one (its channels must
// match), else on a track of its own. Where it lands is the playhead
// (the edit insertion), which is the importer's own reading of the selection.
//
// The copy takes time, so insert() answers whether the import STARTED; the
// end of it is poll()'s, called on the interface thread, and a failure then
// is held by the panel. The loop is not time-stretched on the way in (the
// stretch is the engine's, offline, and has no import path yet): when its
// tempo is not the session's, the panel is told so, in the same notice.
#pragma once

#include <functional>
#include <string>

#include "audio_importer.h"
#include "sonora/loops/loop_source.h"

namespace sonora::ui {

class EditController;

class ImportLoopInserter final : public loops::ILoopInserter {
public:
    struct Hooks {
        std::function<std::string()> session_folder;  // where the engine writes this session
        std::function<bool()> recording;
        std::function<double()> session_bpm;          // 0 = none
        // A message the operator must see, after insert() has returned.
        std::function<void(const std::string&)> held;
    };

    ImportLoopInserter(EditController& ctl, Hooks hooks) : importer_(ctl), hooks_(std::move(hooks)) {}

    bool insert(const loops::LoopEntry& entry, int track_index, std::uint64_t position_frames) override;
    std::string refusal() const override { return refusal_; }

    bool busy() const { return importer_.state() == AudioImporter::State::Running; }
    // Interface thread. Finishes a copy that is done; true when the document
    // changed or a message was held, so the caller refreshes its views.
    bool poll();

private:
    AudioImporter importer_;
    Hooks hooks_;
    loops::LoopEntry pending_;
    std::string refusal_;
};

}  // namespace sonora::ui
