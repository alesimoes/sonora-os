// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The file stem an ssp/1 tool's schema and examples are stored under
// (docs/protocol/ssp/v1/<stem>.schema.json, examples/<stem>.valid.json).
// Normally the ssp id itself. Windows refuses a path whose name before the
// first dot is a device name (AUX, CON, NUL, PRN, COM1-9, LPT1-9, any case):
// `aux.add.schema.json` stopped every Windows checkout of the repository
// (nightly run 48076319013). Such an id gets a leading underscore. Only the
// file name changes: the tool's id, MCP name, `title` and `$id` stay the
// ssp id, and the tool server reads the id from `title`, never the file name.

#include <cctype>
#include <string>

namespace sonora::api {

inline bool ssp_windows_device_name(const std::string& head) {
    std::string h;
    for (char c : head) h += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (h == "aux" || h == "con" || h == "nul" || h == "prn") return true;
    return h.size() == 4 && (h.compare(0, 3, "com") == 0 || h.compare(0, 3, "lpt") == 0) &&
           h[3] >= '1' && h[3] <= '9';
}

inline std::string ssp_file_stem(const std::string& id) {
    const std::string head = id.substr(0, id.find('.'));
    return ssp_windows_device_name(head) ? "_" + id : id;
}

}  // namespace sonora::api
