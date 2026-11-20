// SPDX-License-Identifier: GPL-3.0-or-later
//
// Missing media on the control thread (ADR-0301): the reason a source file
// does not open, the standing MissingMedia set a plan report makes, the
// refusal of a render that would read a missing file, and a relink target
// brought into the session folder (ADR-0018). Everything here allocates or
// touches the filesystem: never the audio thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/missing_media.h"
#include "sonora/model/model.h"
#include "sonora/plan_builder.h"

namespace sonora::missing_source {

inline constexpr const char* kNotFound = "not found";

// Whether a regular file is at `path` now.
bool present(const std::string& path);

// In the words the contract names: "not found", "not readable", else the
// reader's own reason without the path in front of it ("not a RIFF/WAVE
// file", ...), cut to api::kMissingMediaMaxReason.
std::string reason(const std::string& path, const std::string& reader_error);

// The standing set of a plan's missing sources, in the report's order.
api::MissingMedia standing_set(const std::vector<MissingRef>& missing);

// The sources a render of [start, end) of `snapshot` would read whose files
// in `folder` do not open; `end` 0 runs to the session's end. Read are the
// unmuted regions of each audio track's active playlist, on a track the mix
// does not mute and, while any track is soloed, that is soloed. Each source
// once, by id; `clips` counts the regions reached.
std::vector<MissingRef> unreadable_in_range(const model::Snapshot& snapshot,
                                            const std::string& folder, uint64_t start,
                                            uint64_t end);

// Empty when nothing a render of [start, end) reads is missing; else why
// `what` ("bounce", "stem export") is refused, naming every file.
std::string render_refusal(const model::Snapshot& snapshot, const std::string& folder,
                           uint64_t start, uint64_t end, const std::string& what);

// A RelinkSource's path made one the document may store: relative paths
// stay as they are; an absolute one inside `folder` becomes relative to it;
// one outside is copied durably into "<folder>/Audio Files/" under a free
// name, and that copy is the path. False, with `why`, when the copy fails.
bool into_folder(const std::string& folder, std::string& path, std::string& why);

}  // namespace sonora::missing_source
