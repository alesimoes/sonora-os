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
// path is the original source's path as the session names it; start and
// length are the frames of it the region used; notes is the tune PARAM.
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
    std::string notes;   // the PARAM exactly as received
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

// Canonical JSON (common/json's writer). Refuses an empty path, a length of
// 0 or notes that do not parse, so a file the reader refuses is never written.
bool write_tune_sidecar(const TuneSidecar& sidecar, std::string& text, std::string& why);

// Refuses, with `why` naming the field: text that is not JSON, a schema
// other than kTuneSidecarSchema, a missing or mistyped field, an empty path,
// a length of 0, or notes that parse_tune_param refuses. `out` is then
// untouched.
bool read_tune_sidecar(const std::string& text, TuneSidecar& out, std::string& why);

}  // namespace sonora::pitch
