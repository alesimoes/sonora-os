// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the check looks and whom it trusts (ADR-0344 section 6): the build's
// defaults (CMake SONORA_UPDATE_BASE_URL and SONORA_UPDATE_PUBLIC_KEYS, both
// empty until the owner sets them, which leaves the check "not configured"),
// the user's base URL, and the administrator's file, whose empty value
// disables the check for good. The caller passes the file's path: this
// module names no OS path (ADR-0008).
//
// Neutral (ADR-0008). Never on the audio thread.
#pragma once

#include <string>
#include <string_view>

namespace sonora::update {

std::string build_base_url();
// "hex,hex": the current public key and, during a rotation, the next.
std::string build_public_keys();

struct AdminConfig {
    bool present = false;   // the file exists and has a base_url line
    std::string base_url;   // empty: disabled for good
};

// "base_url=<url>" lines; '#' starts a comment; the last line wins.
AdminConfig parse_admin_config(std::string_view text);
// Reads the file at `path`; absent is AdminConfig{} (not present).
AdminConfig read_admin_config(const std::string& path);

// The administrator's choice, then the user's, then the build's.
std::string resolve_base_url(const AdminConfig& admin, const std::string& user,
                             const std::string& build);

}  // namespace sonora::update
