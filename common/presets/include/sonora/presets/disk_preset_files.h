// SPDX-License-Identifier: GPL-3.0-or-later
//
// PresetFiles on a real disk (ADR-0330 §4): std::filesystem for listing and
// renaming, common/platform for the exclusive create and the syncs, so the
// module stays neutral (ADR-0008 §1). Atomic write: an exclusive temp file
// beside the target, fdatasync, rename over the target, sync the folder.
#pragma once

#include <string>

#include "sonora/presets/preset_files.h"
#include "sonora/presets/preset_library.h"

namespace sonora::presets {

class DiskPresetFiles : public PresetFiles {
public:
    bool list(const std::string& dir, std::vector<std::string>& names,
              std::string& error) const override;
    bool read(const std::string& path, std::size_t max_bytes, std::string& out,
              std::string& error) const override;
    bool write_atomic(const std::string& dir, const std::string& name,
                      std::string_view bytes, std::string& error) override;
    bool remove(const std::string& path, std::string& error) override;
};

// The installed roots: `<data_root>/presets` for the factory tier (the
// caller passes the install's share/sonora) and platform::user_config_dir()
// + "/presets" for the user's. `user` is empty when no config dir is known;
// the library then lists the factory tier only and refuses put().
PresetDirs system_preset_dirs(const std::string& data_root);

}  // namespace sonora::presets
