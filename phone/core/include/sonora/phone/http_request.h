// SPDX-License-Identifier: GPL-3.0-or-later
//
// The phone helper's HTTP request parser (ADR-0361 section 5). Strict on
// purpose: four routes, no bodies, nothing a browser does not send. Anything
// it does not take is answered with a bare 404 by the caller.
#pragma once

#include <cstddef>
#include <string>

namespace sonora::phone {

constexpr std::size_t kMaxRequestBytes = 4096;

struct HttpRequest {
    std::string method;   // GET or POST
    std::string target;   // the path, starting with '/'
    std::string host;
    std::string origin;
    bool has_origin = false;
    std::string x_sonora;
};

enum class ParseResult {
    Incomplete,   // no blank line yet, and under the cap
    Complete,
    Bad,          // malformed, a body, or a method we do not serve
    TooLarge,     // the head passed kMaxRequestBytes
};

// Parses the head of the one request a connection may send. `bytes` is
// everything read so far.
ParseResult parse_request(const std::string& bytes, HttpRequest& out);

}  // namespace sonora::phone
