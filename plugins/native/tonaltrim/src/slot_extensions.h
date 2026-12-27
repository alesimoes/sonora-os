// SPDX-License-Identifier: GPL-3.0-or-later
//
// A file slot's extension list ("json,wav": lower-case, comma separated, no
// dots, files.h) against a path. Control threads: it allocates.
#pragma once

#include <algorithm>
#include <cstddef>
#include <string>

namespace sonora::native::slot_ext {

// The part of `path` after its last dot, lower-cased; empty without one.
inline std::string extension_of(const std::string& path) {
    const std::size_t dot = path.find_last_of("./\\");
    if (dot == std::string::npos || path[dot] != '.') return {};
    std::string ext = path.substr(dot + 1);
    for (char& c : ext)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return ext;
}

// Whether `ext` is one of `list` (comma separated, no dots).
inline bool listed(const std::string& list, const std::string& ext) {
    if (ext.empty()) return false;
    std::size_t at = 0;
    while (at <= list.size()) {
        const std::size_t comma = std::min(list.find(',', at), list.size());
        if (list.compare(at, comma - at, ext) == 0) return true;
        at = comma + 1;
    }
    return false;
}

}  // namespace sonora::native::slot_ext
