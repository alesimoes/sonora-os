// SPDX-License-Identifier: GPL-3.0-or-later
//
// The file written beside each tuned copy (ADR-0360 section 6):
// `<track>_pitch_NN.tune.json` names the original source and keeps the note
// list as received, so the next edit renders from the original and the
// "remove unused audio" scan keeps the take. This header reads and writes
// the text only; the engine writes the file (temporary name, fsync, rename)
// in engine/pitch.
//
//   {
//     "schema": 1,
//     "original": {
//       "path": "Audio Files/Vox_01.wav",
//       "start": 0,
//       "length": 480000
//     },
//     "notes": "n=0:4800:-900:100:50:100:0"
//   }
//
// path is the original source's path as the session names it, relative to
// the session folder (never absolute, never through ".."); start and length
// are the frames of it the copy holds (copy frame f is original frame
// start + f); notes is a tune PARAM whose note frames count from `start`, so
// they stay right whatever the region is trimmed or split to later.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/api/pitch_tune.h"

namespace sonora::pitch {

inline constexpr int64_t kTuneSidecarSchema = 1;
inline constexpr const char* kTuneSidecarSuffix = ".tune.json";

struct TuneSidecar {
    int64_t schema = kTuneSidecarSchema;
    std::string original_path;
    uint64_t original_start = 0;
    uint64_t original_length = 0;
    std::string notes;   // a tune PARAM, note frames counted from original_start
    api::TuneSpec spec;  // filled by read_tune_sidecar; write ignores it
};

// `audio` is the copy's file name or path; ".wav" is replaced, any other name
// gets the suffix appended.
inline std::string tune_sidecar_name(const std::string& audio) {
    const std::string wav = ".wav";
    if (audio.size() > wav.size() &&
        audio.compare(audio.size() - wav.size(), wav.size(), wav) == 0) {
        return audio.substr(0, audio.size() - wav.size()) + kTuneSidecarSuffix;
    }
    return audio + kTuneSidecarSuffix;
}

// Whether `path` names a file inside the session folder: relative, no "..".
bool tune_sidecar_path_ok(const std::string& path);

// Canonical JSON (common/json's writer). Refuses a path that is not
// session-relative, a length of 0, notes that do not parse or end past
// `length`, so a file the reader refuses is never written.
bool write_tune_sidecar(const TuneSidecar& sidecar, std::string& text, std::string& why);

// Refuses, with `why` naming the field: text that is not JSON, a schema
// other than kTuneSidecarSchema, a missing or mistyped field, an empty,
// absolute or ".." path, a length of 0, notes that parse_tune_param refuses
// or that end past `length`. `out` is then untouched.
bool read_tune_sidecar(const std::string& text, TuneSidecar& out, std::string& why);

}  // namespace sonora::pitch
