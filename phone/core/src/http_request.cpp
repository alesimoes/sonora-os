// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/phone/http_request.h"

#include <cctype>
#include <string>

namespace sonora::phone {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trim(const std::string& s) {
    std::size_t a = 0;
    std::size_t b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) --b;
    return s.substr(a, b - a);
}

// Visible ASCII only: no control bytes, no spaces, nothing past 0x7e.
bool visible(const std::string& s) {
    for (char c : s) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u <= 0x20 || u >= 0x7f) return false;
    }
    return !s.empty();
}

bool printable_value(const std::string& s) {
    for (char c : s) {
        const unsigned char u = static_cast<unsigned char>(c);
        if ((u < 0x20 && u != '\t') || u >= 0x7f) return false;
    }
    return true;
}

bool parse_request_line(const std::string& line, HttpRequest& out) {
    const std::size_t a = line.find(' ');
    if (a == std::string::npos) return false;
    const std::size_t b = line.find(' ', a + 1);
    if (b == std::string::npos || line.find(' ', b + 1) != std::string::npos) return false;
    out.method = line.substr(0, a);
    out.target = line.substr(a + 1, b - a - 1);
    const std::string version = line.substr(b + 1);
    if (out.method != "GET" && out.method != "POST") return false;
    if (version != "HTTP/1.1" && version != "HTTP/1.0") return false;
    return visible(out.target) && out.target[0] == '/';
}

// One header line into `out`; false for anything a strict server refuses.
bool take_header(const std::string& line, HttpRequest& out, bool& saw_host, std::size_t& length) {
    // A folded continuation line is obsolete and a smuggling vector.
    if (line[0] == ' ' || line[0] == '\t') return false;
    const std::size_t colon = line.find(':');
    if (colon == std::string::npos || colon == 0) return false;
    const std::string name = lower(line.substr(0, colon));
    if (!visible(name)) return false;
    const std::string value = trim(line.substr(colon + 1));
    if (!printable_value(value)) return false;
    if (name == "host") {
        if (saw_host) return false;
        saw_host = true;
        out.host = value;
    } else if (name == "origin") {
        if (out.has_origin) return false;
        out.has_origin = true;
        out.origin = value;
    } else if (name == "x-sonora") {
        out.x_sonora = value;
    } else if (name == "transfer-encoding") {
        return false;
    } else if (name == "content-length") {
        // Digits only and small: a length is where smuggling starts.
        if (length != std::string::npos || value.empty() || value.size() > 4) return false;
        for (char c : value) {
            if (c < '0' || c > '9') return false;
        }
        length = static_cast<std::size_t>(std::stoul(value));
        if (length > kMaxBodyBytes) return false;
    }
    return true;
}

}  // namespace

ParseResult parse_request(const std::string& bytes, HttpRequest& out) {
    const std::size_t end = bytes.find("\r\n\r\n");
    if (end == std::string::npos) {
        return bytes.size() >= kMaxRequestBytes ? ParseResult::TooLarge : ParseResult::Incomplete;
    }
    if (end + 4 > kMaxRequestBytes) return ParseResult::TooLarge;
    out = HttpRequest{};
    std::size_t length = std::string::npos;   // none seen yet
    std::size_t at = 0;
    bool first = true;
    bool saw_host = false;
    while (at < end) {
        const std::size_t eol = bytes.find("\r\n", at);
        const std::string line = bytes.substr(at, eol - at);
        at = eol + 2;
        if (line.empty() || line.find('\r') != std::string::npos ||
            line.find('\n') != std::string::npos) {
            return ParseResult::Bad;
        }
        if (first) {
            if (!parse_request_line(line, out)) return ParseResult::Bad;
            first = false;
            continue;
        }
        if (!take_header(line, out, saw_host, length)) return ParseResult::Bad;
    }
    if (first || !saw_host) return ParseResult::Bad;
    if (length == std::string::npos) length = 0;
    if (length != 0 && out.method != "POST") return ParseResult::Bad;
    // Bytes past the declared body are a second request: never served.
    if (bytes.size() > end + 4 + length) return ParseResult::Bad;
    if (bytes.size() < end + 4 + length) return ParseResult::Incomplete;
    out.body = bytes.substr(end + 4);
    return ParseResult::Complete;
}

}  // namespace sonora::phone
