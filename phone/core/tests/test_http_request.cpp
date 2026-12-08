// SPDX-License-Identifier: GPL-3.0-or-later
//
// The phone helper's request parser (ADR-0361 section 5): what a phone's
// browser sends is taken, everything a strict server must refuse is Bad or
// TooLarge, and a request still arriving is Incomplete.
#include <cstdio>
#include <string>

#include "sonora/phone/http_request.h"

using sonora::phone::HttpRequest;
using sonora::phone::kMaxRequestBytes;
using sonora::phone::parse_request;
using sonora::phone::ParseResult;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

ParseResult parse(const std::string& bytes) {
    HttpRequest r;
    return parse_request(bytes, r);
}

void a_browser_request_is_taken() {
    HttpRequest r;
    const std::string get =
        "GET /abc/state HTTP/1.1\r\nHost: 192.168.1.5:8737\r\nAccept: */*\r\n"
        "User-Agent: Phone\r\n\r\n";
    CHECK(parse_request(get, r) == ParseResult::Complete);
    CHECK(r.method == "GET" && r.target == "/abc/state" && r.host == "192.168.1.5:8737");
    CHECK(!r.has_origin && r.x_sonora.empty());

    const std::string post =
        "POST /abc/play HTTP/1.1\r\nhost: 192.168.1.5:8737\r\nOrigin: http://192.168.1.5:8737\r\n"
        "X-Sonora: 1\r\nContent-Length: 0\r\n\r\n";
    CHECK(parse_request(post, r) == ParseResult::Complete);
    CHECK(r.method == "POST" && r.has_origin && r.origin == "http://192.168.1.5:8737");
    CHECK(r.x_sonora == "1");
}

void a_request_still_arriving_is_incomplete() {
    CHECK(parse("GET /abc HTTP/1.1\r\nHost: a:1\r\n") == ParseResult::Incomplete);
    CHECK(parse("GET /abc HTTP/1.1\r\nHo") == ParseResult::Incomplete);
    CHECK(parse("") == ParseResult::Incomplete);
}

// The page's stats line is the one body: taken whole, waited for until then.
void a_small_post_body_is_taken() {
    HttpRequest r;
    const std::string head = "POST /abc/stats HTTP/1.1\r\nHost: a:1\r\nX-Sonora: 1\r\nContent-Length: 11\r\n\r\n";
    CHECK(parse_request(head + "underruns=", r) == ParseResult::Incomplete);
    CHECK(parse_request(head + "underruns=0", r) == ParseResult::Complete);
    CHECK(r.body == "underruns=0" && r.method == "POST");
    CHECK(parse_request("POST /abc/play HTTP/1.1\r\nHost: a:1\r\n\r\n", r) == ParseResult::Complete);
    CHECK(r.body.empty());
}

void oversize_is_refused() {
    std::string big = "GET /abc HTTP/1.1\r\nHost: a:1\r\nX-Pad: ";
    big += std::string(kMaxRequestBytes, 'a');
    CHECK(parse(big) == ParseResult::TooLarge);
    CHECK(parse(big + "\r\n\r\n") == ParseResult::TooLarge);
}

void malformed_is_bad() {
    const char* bad[] = {
        "PUT /abc HTTP/1.1\r\nHost: a:1\r\n\r\n",
        "OPTIONS /abc HTTP/1.1\r\nHost: a:1\r\n\r\n",
        "GET abc HTTP/1.1\r\nHost: a:1\r\n\r\n",
        "GET /abc HTTP/2\r\nHost: a:1\r\n\r\n",
        "GET /a bc HTTP/1.1\r\nHost: a:1\r\n\r\n",
        "GET /abc HTTP/1.1\r\n\r\n",                                   // no Host
        "GET /abc HTTP/1.1\r\nHost: a:1\r\nHost: b:1\r\n\r\n",          // two Hosts
        "GET /abc HTTP/1.1\r\nHost: a:1\r\n folded\r\n\r\n",
        "GET /abc HTTP/1.1\r\nHost a:1\r\n\r\n",
        "GET /abc HTTP/1.1\r\nHost: a:1\r\nContent-Length: 5\r\n\r\nhello",   // a body on GET
        "POST /abc/stats HTTP/1.1\r\nHost: a:1\r\nContent-Length: 513\r\n\r\n",  // over the cap
        "POST /abc/stats HTTP/1.1\r\nHost: a:1\r\nContent-Length: +5\r\n\r\nhello",
        "POST /abc/stats HTTP/1.1\r\nHost: a:1\r\nContent-Length: 5\r\nContent-Length: 5\r\n\r\nhello",
        "POST /abc/stats HTTP/1.1\r\nHost: a:1\r\nContent-Length: 2\r\n\r\nhiGET / HTTP/1.1\r\n",
        "POST /abc/play HTTP/1.1\r\nHost: a:1\r\nTransfer-Encoding: chunked\r\n\r\n",
        "GET /abc HTTP/1.1\r\nHost: a:1\r\n\r\nGET /abc HTTP/1.1\r\n",  // a second request
        "GET /abc HTTP/1.1\nHost: a:1\r\n\r\n",
        "GET /abc HTTP/1.1\r\nHost: a\x01:1\r\n\r\n",
        "GET /abc HTTP/1.1\r\nOrigin: x\r\nOrigin: y\r\nHost: a:1\r\n\r\n",
    };
    for (const char* b : bad) {
        if (parse(b) != ParseResult::Bad) {
            std::fprintf(stderr, "  not refused: %s\n", b);
            ++failures;
        }
    }
}

}  // namespace

int main() {
    a_browser_request_is_taken();
    a_request_still_arriving_is_incomplete();
    a_small_post_body_is_taken();
    oversize_is_refused();
    malformed_is_bad();
    if (failures != 0) return 1;
    std::printf("phone_http_request: ok\n");
    return 0;
}
