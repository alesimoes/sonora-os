// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/update/semver.h"

namespace sonora::update {

namespace {

// One numeric field, no sign, no leading zero, at most nine digits so it
// fits uint32_t.
bool take_number(std::string_view& s, uint32_t& out) {
    std::size_t n = 0;
    while (n < s.size() && s[n] >= '0' && s[n] <= '9') ++n;
    if (n == 0 || n > 9 || (n > 1 && s[0] == '0')) return false;
    out = 0;
    for (std::size_t i = 0; i < n; ++i) out = out * 10 + static_cast<uint32_t>(s[i] - '0');
    s.remove_prefix(n);
    return true;
}

bool take_dot(std::string_view& s) {
    if (s.empty() || s[0] != '.') return false;
    s.remove_prefix(1);
    return true;
}

bool tag_chars(std::string_view s) {
    if (s.empty()) return false;
    for (char c : s) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        c == '.' || c == '-';
        if (!ok) return false;
    }
    return true;
}

}  // namespace

bool parse_version(std::string_view text, Version& out) {
    Version v;
    std::string_view s = text;
    if (!take_number(s, v.major) || !take_dot(s) || !take_number(s, v.minor) || !take_dot(s) ||
        !take_number(s, v.patch))
        return false;
    const std::size_t plus = s.find('+');
    const std::string_view build = plus == std::string_view::npos ? std::string_view{} : s.substr(plus + 1);
    std::string_view pre = s.substr(0, plus);
    if (plus != std::string_view::npos && !tag_chars(build)) return false;
    if (!pre.empty()) {
        if (pre[0] != '-') return false;
        pre.remove_prefix(1);
        if (!tag_chars(pre)) return false;
        v.pre = std::string(pre);
    }
    out = v;
    return true;
}

int compare_versions(const Version& a, const Version& b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    if (a.pre == b.pre) return 0;
    if (a.pre.empty()) return 1;
    if (b.pre.empty()) return -1;
    return a.pre < b.pre ? -1 : 1;
}

}  // namespace sonora::update
