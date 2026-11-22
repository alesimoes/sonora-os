// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/update/config.h"

#include <fstream>
#include <sstream>

#ifndef SONORA_UPDATE_BASE_URL
#define SONORA_UPDATE_BASE_URL ""
#endif
#ifndef SONORA_UPDATE_PUBLIC_KEYS
#define SONORA_UPDATE_PUBLIC_KEYS ""
#endif

namespace sonora::update {

namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

}  // namespace

std::string build_base_url() { return SONORA_UPDATE_BASE_URL; }
std::string build_public_keys() { return SONORA_UPDATE_PUBLIC_KEYS; }

AdminConfig parse_admin_config(std::string_view text) {
    AdminConfig c;
    constexpr std::string_view key = "base_url";
    while (!text.empty()) {
        const std::size_t nl = text.find('\n');
        std::string_view line = trim(text.substr(0, nl));
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        if (line.empty() || line[0] == '#') continue;
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos || trim(line.substr(0, eq)) != key) continue;
        c.present = true;
        c.base_url = std::string(trim(line.substr(eq + 1)));
    }
    return c;
}

AdminConfig read_admin_config(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream text;
    text << in.rdbuf();
    return parse_admin_config(text.str());
}

std::string resolve_base_url(const AdminConfig& admin, const std::string& user, const std::string& build) {
    if (admin.present) return admin.base_url;
    if (!user.empty()) return user;
    return build;
}

}  // namespace sonora::update
