// SPDX-License-Identifier: GPL-3.0-or-later
//
// about.get's reply text (ADR-0343, protocol 112).
#include "sonora/api/about.h"

#include <string>

namespace sonora::api {

namespace {

constexpr const char* kFormatKey = "about.info";

struct Field {
    const char* key;
    std::string AboutInfo::*text;   // null for `protocol`
    bool required;
};

constexpr Field kFields[] = {
    {"version", &AboutInfo::version, true},
    {"build_id", &AboutInfo::build_id, true},
    {"commit_date", &AboutInfo::commit_date, true},
    {"channel", &AboutInfo::channel, true},
    {"protocol", nullptr, true},
    {"license", &AboutInfo::license, true},
    {"image_build_id", &AboutInfo::image_build_id, false},
};
constexpr std::size_t kFieldCount = sizeof(kFields) / sizeof(kFields[0]);

std::string field_refusal(const Field& f, const std::string& value) {
    const std::string key = f.key;
    if (value.empty()) return f.required ? key + " is empty" : std::string();
    if (value.size() > kMaxAboutFieldBytes) {
        return key + " of " + std::to_string(value.size()) + " bytes is over the cap of " +
               std::to_string(kMaxAboutFieldBytes);
    }
    for (const char c : value) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7F || c == '=') {
            return key + " holds byte " + std::to_string(u) + ", which the text cannot carry";
        }
    }
    return {};
}

bool parse_u32(std::string_view s, uint32_t& out) {
    if (s.empty() || s.size() > 10) return false;
    uint64_t v = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<uint64_t>(c - '0');
    }
    if (v > 0xFFFFFFFFull) return false;
    out = static_cast<uint32_t>(v);
    return true;
}

}  // namespace

std::string encode_about_info(const AboutInfo& info) {
    std::string out = std::string(kFormatKey) + "=" + std::to_string(kAboutInfoFormat) + "\n";
    for (const Field& f : kFields) {
        out += f.key;
        out += '=';
        out += f.text ? info.*(f.text) : std::to_string(info.protocol);
        out += '\n';
    }
    return out;
}

std::string validate_about_info(const AboutInfo& info) {
    for (const Field& f : kFields) {
        if (!f.text) continue;
        std::string why = field_refusal(f, info.*(f.text));
        if (!why.empty()) return why;
    }
    if (!is_known_channel(info.channel)) {
        return "channel \"" + info.channel + "\" is not deb, windows, image, dev or tgz";
    }
    if (info.protocol == 0) return "protocol is 0";
    return {};
}

bool decode_about_info(std::string_view text, AboutInfo& info, std::string& why) {
    info = AboutInfo{};
    why.clear();
    if (text.size() > kMaxAboutInfoBytes) {
        why = "about.info of " + std::to_string(text.size()) + " bytes is over the cap of " +
              std::to_string(kMaxAboutInfoBytes);
        return false;
    }
    bool seen[kFieldCount] = {};
    bool first = true;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) end = text.size();
        const std::string_view line = text.substr(pos, end - pos);
        pos = end + 1;
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            why = "about.info line \"" + std::string(line) + "\" has no '='";
            return false;
        }
        const std::string_view key = line.substr(0, eq);
        const std::string_view value = line.substr(eq + 1);
        if (first) {
            uint32_t format = 0;
            if (key != kFormatKey || !parse_u32(value, format) || format < 1) {
                why = "about.info does not start with \"about.info=<format>\"";
                return false;
            }
            first = false;
            continue;
        }
        for (std::size_t i = 0; i < kFieldCount; ++i) {
            if (key != kFields[i].key) continue;
            if (seen[i]) {
                why = "about.info names " + std::string(key) + " twice";
                return false;
            }
            seen[i] = true;
            if (kFields[i].text) {
                info.*(kFields[i].text) = std::string(value);
            } else if (!parse_u32(value, info.protocol)) {
                why = "about.info protocol \"" + std::string(value) + "\" is not a number";
                return false;
            }
        }
    }
    if (first) {
        why = "about.info is empty";
        return false;
    }
    for (std::size_t i = 0; i < kFieldCount; ++i) {
        if (kFields[i].required && !seen[i]) {
            why = std::string("about.info has no ") + kFields[i].key;
            return false;
        }
    }
    why = validate_about_info(info);
    return why.empty();
}

}  // namespace sonora::api
