// SPDX-License-Identifier: GPL-3.0-or-later
//
// Models and responses a session names and does not hold (docs/user/
// tone-library.md, "When a session's file is missing"). An insert's saved
// state names each file by its sha256 and a path in the session folder
// ("Plugin Files/<sha256>/<name>", ADR-0029 §6, ADR-0323 §2). When a session
// arrives without one of them (copied without its folder, a file deleted),
// the plug-in passes the signal through and the session still opens; this
// lists what is missing and finds it again by its sha256:
//
//   - in the shared tone library, when the library holds the same file;
//   - in a file the operator points at, taken only when its bytes are the
//     missing file's, and optionally imported into the library.
//
// Either way the answer is a path for plugin.file.set (ADR-0345): the engine
// loads it and copies it back into the session at the next save. Qt-free;
// control-thread code (it reads and hashes files).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/ui_tone_match/shared_shelf.h"
#include "sonora/ui_tone_match/slot_picker.h"

namespace sonora::ui_tone_match {

struct MissingModel {
    std::uint64_t insert = 0;
    std::string track;         // the track's name, for the list
    std::string plugin;        // the plug-in's name
    std::string path;          // session-relative, as the state names it
    std::string file;          // its base name
    std::string sha256;
    std::string kind;          // "nam" or "ir"
    std::string problem;       // "missing" or "changed on disk"
    bool in_library = false;   // the shared library holds the same bytes
    std::string library_name;
};

// Every .nam and .wav plugin file the document's insert states name that
// `folder` does not hold with the bytes it names, in document order.
std::vector<MissingModel> find_missing_models(const std::string& folder, const model::Snapshot& document,
                                              const SharedShelf& shelf);

struct RelinkAnswer {
    bool ok = false;
    std::string path;  // for plugin.file.set, when ok
    std::string text;  // the refusal and what to do, or what was done
};

// The library's copy.
RelinkAnswer relink_from_library(const MissingModel& m, const SharedShelf& shelf);
// A file the operator chose: refused unless it is the missing file. With
// `import`, it is also added to the library (licence unknown until edited)
// and the library's copy is what the slot gets.
RelinkAnswer relink_from_file(const MissingModel& m, const std::string& chosen, const SharedShelf& shelf,
                              bool import);

// Which of the insert's slots the file goes back into: the one that names
// it, else the first that takes its extension. Empty when none does.
std::string slot_for(const MissingModel& m, const std::vector<PickerSlot>& file_slots);

}  // namespace sonora::ui_tone_match
