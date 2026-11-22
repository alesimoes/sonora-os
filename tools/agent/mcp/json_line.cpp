// SPDX-License-Identifier: GPL-3.0-or-later
#include "json_line.h"

#include <cstdio>
#include <string_view>

namespace sonora::agent::mcp {
namespace {

// Length of the UTF-8 sequence at s[i], or 0 when it is not one the parser
// of common/json would accept.
std::size_t utf8_len(std::string_view s, std::size_t i) {
    const auto c = static_cast<unsigned char>(s[i]);
    std::size_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3
                  : (c >> 3) == 0x1E ? 4 : 0;
    if (n == 0 || i + n > s.size()) return 0;
    return json::valid_utf8(s.substr(i, n)) ? n : 0;
}

void put_string(std::string_view s, std::string& out) {
    out += '"';
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
            ++i;
        } else if (c < 0x20) {
            switch (c) {
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: {
                char buf[8];
                std::snprintf(buf, sizeof buf, "\\u%04x", c);
                out += buf;
            }
            }
            ++i;
        } else if (c < 0x80) {
            out += static_cast<char>(c);
            ++i;
        } else {
            const std::size_t n = utf8_len(s, i);
            if (n == 0) {
                out += "\xEF\xBF\xBD";
                ++i;
            } else {
                out.append(s.data() + i, n);
                i += n;
            }
        }
    }
    out += '"';
}

void put(const json::Value& v, std::string& out) {
    switch (v.type()) {
    case json::Value::Type::Null: out += "null"; break;
    case json::Value::Type::Bool: out += v.as_bool() ? "true" : "false"; break;
    case json::Value::Type::Number:
        out += v.text().empty() ? std::string("0") : v.text();
        break;
    case json::Value::Type::String: put_string(v.text(), out); break;
    case json::Value::Type::Array: {
        out += '[';
        bool first = true;
        for (const auto& item : v.items()) {
            if (!first) out += ',';
            first = false;
            put(item, out);
        }
        out += ']';
        break;
    }
    case json::Value::Type::Object: {
        out += '{';
        bool first = true;
        for (const auto& [key, member] : v.members()) {
            if (!first) out += ',';
            first = false;
            put_string(key, out);
            out += ':';
            put(member, out);
        }
        out += '}';
        break;
    }
    }
}

}  // namespace

std::string to_line(const json::Value& v) {
    std::string out;
    put(v, out);
    return out;
}

}  // namespace sonora::agent::mcp
