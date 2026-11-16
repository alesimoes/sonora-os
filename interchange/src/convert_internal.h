// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <vector>

#include "sonora/interchange/foreign_import.h"

namespace sonora::interchange {

// sonora-convert's `import`, chosen by extension; defined beside it in
// convert.cpp, used by import_foreign.
bool import_by_extension(const std::string& in, const std::string& dest, model::Snapshot& snap,
                         ConversionReport& report, std::string& error,
                         const ForeignProgress& progress);

// The media files an .aaf refers to that are nowhere to be found, by name.
bool aaf_missing_media(const std::string& in, std::vector<std::string>& missing,
                       std::string& error);

}  // namespace sonora::interchange
