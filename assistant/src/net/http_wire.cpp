// SPDX-License-Identifier: GPL-3.0-or-later
#include "http_wire.h"

#include <cctype>
#include <cstdlib>

namespace sonora::assistant {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The value of header `name` (lower case) in the header block, or npos-flag.
bool header(const std::string& head_lower, const std::string& name, std::string& value) {
    const std::string needle = "\r\n" + name + ":";
    auto at = head_lower.find(needle);
    if (at == std::string::npos) return false;
    auto start = at + needle.size();
    auto end = head_lower.find("\r\n", start);
    value = head_lower.substr(start, end - start);
    while (!value.empty() && value.front() == ' ') value.erase(0, 1);
    while (!value.empty() && value.back() == ' ') value.pop_back();
    return true;
}

bool is_chunked(const std::string& head_lower) {
    std::string te;
    return header(head_lower, "transfer-encoding", te) && te.find("chunked") != std::string::npos;
}

// Decodes a chunked body; false while incomplete or when malformed.
bool dechunk(const std::string& in, std::string& out) {
    out.clear();
    std::size_t pos = 0;
    for (;;) {
        auto eol = in.find("\r\n", pos);
        if (eol == std::string::npos) return false;
        char* end = nullptr;
        const std::string size_line = in.substr(pos, eol - pos);
        unsigned long n = std::strtoul(size_line.c_str(), &end, 16);
        if (end == size_line.c_str()) return false;
        pos = eol + 2;
        if (n == 0) return true;
        if (n > in.size() || in.size() - pos < n + 2) return false;
        out.append(in, pos, n);
        pos += n + 2;
    }
}

}  // namespace

bool header_safe(const std::string& v) {
    for (unsigned char c : v)
        if (c < 0x20 || c == 0x7f) return false;
    return !v.empty();
}

bool parse_https_url(const std::string& u, Url& o) {
    o = Url{};
    if (u.rfind("https://", 0) != 0) return false;
    const std::string rest = u.substr(8);
    auto slash = rest.find('/');
    const std::string hp = rest.substr(0, slash);
    o.path = slash == std::string::npos ? "/" : rest.substr(slash);
    auto colon = hp.rfind(':');
    o.host = colon == std::string::npos ? hp : hp.substr(0, colon);
    o.port = colon == std::string::npos ? "443" : hp.substr(colon + 1);
    if (o.host.empty() || o.port.empty()) return false;
    // A host or path that could split the request line is not a URL.
    for (char c : o.host + o.path)
        if (c == '\r' || c == '\n' || c == ' ') return false;
    return true;
}

std::string request_head(const Url& u,
                         const std::vector<std::pair<std::string, std::string>>& headers,
                         const std::string& key_header, const std::string& key,
                         std::size_t body_size) {
    std::string h = "POST " + u.path + " HTTP/1.1\r\nHost: " + u.host +
                    "\r\nContent-Type: application/json\r\n";
    for (const auto& kv : headers) h += kv.first + ": " + kv.second + "\r\n";
    h += key_header + ": " + key + "\r\nContent-Length: " + std::to_string(body_size) +
         "\r\nConnection: close\r\n\r\n";
    return h;
}

bool response_complete(const std::string& raw, bool at_eof) {
    auto he = raw.find("\r\n\r\n");
    if (he == std::string::npos) return false;
    const std::string head = lower(raw.substr(0, he + 2));
    if (is_chunked(head)) {
        std::string body;
        return dechunk(raw.substr(he + 4), body);
    }
    std::string cl;
    if (header(head, "content-length", cl))
        return raw.size() >= he + 4 + std::strtoul(cl.c_str(), nullptr, 10);
    return at_eof;
}

bool split_response(const std::string& raw, Response& out) {
    if (raw.rfind("HTTP/", 0) != 0) return false;
    auto sp = raw.find(' ');
    auto he = raw.find("\r\n\r\n");
    if (sp == std::string::npos || he == std::string::npos) return false;
    out.http_status = std::atoi(raw.c_str() + sp + 1);
    const std::string head = lower(raw.substr(0, he + 2));
    if (is_chunked(head)) {
        if (!dechunk(raw.substr(he + 4), out.body)) return false;
    } else {
        out.body = raw.substr(he + 4);
        std::string cl;
        if (header(head, "content-length", cl)) {
            const std::size_t n = std::strtoul(cl.c_str(), nullptr, 10);
            if (out.body.size() < n) return false;
            out.body.resize(n);
        }
    }
    return out.http_status >= 100 && out.http_status < 600;
}

}  // namespace sonora::assistant
