// SPDX-License-Identifier: GPL-3.0-or-later
//
// Restore from autosave (ADR-0303, protocol 105). A Load may ask the engine
// to open the session as of its newer autosave while the saved file stays
// the session file, and DiscardAutosave ("Revert to saved") goes back to
// the saved file. The engine decides which bytes open, so a crash can never
// leave the user's file replaced by an autosave or the session pointing at
// the autosave (plan ui.autosave_restore, section 3).
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace sonora::api {

// ModelAction::Load's path field, when it starts with this and names an
// absolute session file: open that file with restore. A prefix in the path
// rather than a new field, so a Load without it is the protocol-104 Load
// byte for byte (as kLoadTemplatePrefix). Never combined with a template.
inline constexpr const char* kLoadRestoreAutosavePrefix = "@restore-autosave:";

struct LoadOptions {
    // With it the engine compares the file with its autosave: not newer
    // (lower or equal save generation and revision, or none), the file opens
    // and the reply's restored_from_autosave_at is 0; newer, the autosave's
    // document opens, the session file stays `file`, the document is dirty
    // against it, autosaves go on to the autosave file, and Save writes
    // `file` as always.
    bool restore_autosave = false;
};

namespace wire {

// encode_load(file, load) when `options` asks nothing; otherwise the path
// carries kLoadRestoreAutosavePrefix.
std::string encode_load(std::string_view file, std::string_view load, const LoadOptions& options);

// decode_load with the options: the prefix is taken off `file` and sets
// restore_autosave. A restore Load must name an absolute file (a new
// session, a folder or a template has no autosave to restore), so one that
// does not is refused here, in words.
bool decode_load(std::string_view op, std::string& file, std::string_view& load,
                 LoadOptions& options, std::string& error);

}  // namespace wire

}  // namespace sonora::api
