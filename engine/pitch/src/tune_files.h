// SPDX-License-Identifier: GPL-3.0-or-later
// The tune verb's small text files; engine/pitch's own. Control thread.
#pragma once

#include <string>

namespace sonora {

// The whole of `path` into `text`. A missing file is not a failure: `exists`
// is false. False with `why` when it exists and cannot be read.
bool read_text_file(const std::string& path, std::string& text, bool& exists, std::string& why);

}  // namespace sonora
