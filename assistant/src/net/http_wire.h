// SPDX-License-Identifier: GPL-3.0-or-later
//
// The HTTP/1.1 bytes of one POST and its response, kept apart from the
// socket so the framing is tested without a network.
#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "sonora/assistant/http_transport.h"

namespace sonora::assistant {

struct Url {
    std::string host, port, path;
};

// https:// only; http and every other scheme are refused (ADR-0307 §6).
bool parse_https_url(const std::string& url, Url& out);

// True when `v` can sit in a header value: no control character, so a key
// cannot add a header or end the head early.
bool header_safe(const std::string& v);

// The request line and headers, ending in the blank line. `key` goes into
// `key_header` and nowhere else.
std::string request_head(const Url& u,
                         const std::vector<std::pair<std::string, std::string>>& headers,
                         const std::string& key_header, const std::string& key,
                         std::size_t body_size);

// Whether `raw` holds a whole response: by Content-Length, by the last
// chunk, or (at_eof) by the server having closed after the headers.
bool response_complete(const std::string& raw, bool at_eof = false);

// Status and body (chunked transfer decoded). False on anything malformed.
bool split_response(const std::string& raw, Response& out);

}  // namespace sonora::assistant
