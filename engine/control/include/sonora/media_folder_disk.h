// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session folder as Remove Unused Audio reads it (ADR-0358): the disk
// side of FolderLister, SessionFileParser and TakeProbe. Never walks into a
// symlinked folder; a symlinked file is listed, never as `plain`.
//
// The control thread's: it reads the medium, which on a stick can be slow.
#pragma once

#include <string>
#include <vector>

#include "sonora/media_references.h"
#include "sonora/unused_media_scan.h"

namespace sonora {

class DiskMediaFolder final : public FolderLister,
                              public SessionFileParser,
                              public TakeProbe,
                              public TuneLinkReader {
public:
    explicit DiskMediaFolder(std::string folder) : folder_(std::move(folder)) {}

    bool media_files(std::vector<MediaFile>& out, ListFailure& failed) override;
    bool session_files(std::vector<std::string>& out, ListFailure& failed) override;
    bool media_paths(const std::string& path, std::vector<std::string>& out,
                     std::string& why) override;
    bool is_take(const std::string& path) override;
    bool original_of(const std::string& sidecar, std::string& original,
                     std::string& why) override;

private:
    std::string folder_;
};

// Whether `path` (relative) is a regular file reached through no symlink,
// below "Audio Files/" or "Rendered/", inside `folder`: the only file a
// remove may rename. False with `why` otherwise.
bool plain_media_file(const std::string& folder, const std::string& path, std::string& why);

}  // namespace sonora
