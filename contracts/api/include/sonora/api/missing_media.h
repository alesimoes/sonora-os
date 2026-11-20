// SPDX-License-Identifier: GPL-3.0-or-later
//
// Missing media (ADR-0301, protocol 104): an audio source the engine cannot
// open plays silence for the clips that use it, and the session says which.
//
//   Event    EventKind::MissingMedia, a STANDING SET:
//              text  = one line per missing source, encode_missing_media()
//              frame = how many sources are missing in all (the list stops
//                      short of it only when the text would pass
//                      wire::kMaxText)
//              flags = 0
//            Replaced whole at every plan build whose set changed; an empty
//            set (empty text, frame 0) clears it. A client that attaches
//            later is sent the set that stands, when it is not empty.
//   Operation model::RelinkSource (sonora/model/relink_source.h): the
//            interface's Locate. The engine copies a file chosen outside
//            the session folder into it first (ADR-0018) and refuses a
//            relink while a take records.
//
// The path is the one the document stores, relative to the session folder
// the SessionFolder event names; the reason is the reader's own words ("not
// found", "not readable", "not a WAV file").
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/messages.h"

namespace sonora::api {

inline constexpr std::size_t kMissingMediaMaxPath = 4096;
inline constexpr std::size_t kMissingMediaMaxReason = 512;

struct MissingSource {
    uint64_t source_id = 0;   // the model's Source::id, at least 1
    std::string path;         // as stored, relative to the session folder
    std::string reason;       // why it did not open
    uint32_t clips = 0;       // the clips that play silence for it

    bool operator==(const MissingSource& o) const {
        return source_id == o.source_id && path == o.path && reason == o.reason &&
               clips == o.clips;
    }
};

struct MissingMedia {
    std::vector<MissingSource> sources;   // by source id, ascending, each once
    // How many are missing in all: sources.size(), or more when the list
    // did not fit one event.
    uint64_t total = 0;

    bool operator==(const MissingMedia& o) const {
        return sources == o.sources && total == o.total;
    }
};

// "source_id<TAB>clips<TAB>reason<TAB>path\n" per source, decimal; the path
// last, so nothing in it can shift a field. Sources whose line would carry
// the text past wire::kMaxText are left out (they still count in `frame`).
std::string encode_missing_media(const MissingMedia& m);
// False, with `why`, for text this version does not write: a field missing
// or not a number, an id of 0, ids out of order or listed twice, an empty or
// absolute path, a control byte (a tab only in the path), a field past its
// limit.
bool decode_missing_media(const std::string& text, MissingMedia& out, std::string& why);

// The reply to a RelinkSource while a take records, in the words both
// engines use (ADR-0018: the folder does not change under a take).
std::string missing_media_relink_recording();

EngineEvent to_event(const MissingMedia& m);
// Empty when `e`, a MissingMedia event, is one this version can show; else
// why not. The wire decoder refuses what this refuses.
std::string missing_media_event_problem(const EngineEvent& e);
// False, with `why`, for another kind of event or one the above refuses.
bool from_event(const EngineEvent& e, MissingMedia& out, std::string& why);

}  // namespace sonora::api
