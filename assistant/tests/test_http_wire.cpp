// SPDX-License-Identifier: GPL-3.0-or-later
// The HTTP framing of the transport, without a socket.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "../src/net/http_wire.h"

#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            std::exit(1);                                           \
        }                                                           \
    } while (0)

using namespace sonora::assistant;

int main() {
    Url u;
    CHECK(parse_https_url("https://api.anthropic.com/v1/messages", u));
    CHECK(u.host == "api.anthropic.com" && u.port == "443" && u.path == "/v1/messages");
    CHECK(parse_https_url("https://localhost:8443", u) && u.port == "8443" && u.path == "/");
    CHECK(!parse_https_url("http://api.anthropic.com/v1/messages", u));
    CHECK(!parse_https_url("HTTP://x/", u));
    CHECK(!parse_https_url("ftp://x/", u));
    CHECK(!parse_https_url("https:///path", u));
    CHECK(!parse_https_url("https://x/a b", u));
    CHECK(!parse_https_url("https://x/a\r\nEvil: 1", u));

    CHECK(header_safe("sk-ant-abc_DEF-123"));
    CHECK(!header_safe(""));
    CHECK(!header_safe("a\rb") && !header_safe("a\nb") && !header_safe(std::string("a\0b", 3)));

    parse_https_url("https://h/p", u);
    const std::string head = request_head(u, {{"anthropic-version", "2023-06-01"}}, "x-api-key",
                                          "KEY", 7);
    CHECK(head == "POST /p HTTP/1.1\r\nHost: h\r\nContent-Type: application/json\r\n"
                  "anthropic-version: 2023-06-01\r\nx-api-key: KEY\r\nContent-Length: 7\r\n"
                  "Connection: close\r\n\r\n");

    // Content-Length, any header case.
    const std::string cl = "HTTP/1.1 200 OK\r\ncontent-LENGTH: 4\r\n\r\npong";
    CHECK(!response_complete(cl.substr(0, cl.size() - 1)));
    CHECK(response_complete(cl));
    Response r;
    CHECK(split_response(cl, r) && r.http_status == 200 && r.body == "pong");

    // Chunked, as an API behind a proxy may answer.
    const std::string ch =
        "HTTP/1.1 401 Unauthorized\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n2\r\nde\r\n0\r\n\r\n";
    CHECK(!response_complete(ch.substr(0, ch.size() - 7)));
    CHECK(response_complete(ch));
    CHECK(split_response(ch, r) && r.http_status == 401 && r.body == "abcde");

    // Neither: complete only once the server has closed.
    const std::string bare = "HTTP/1.1 500 Oops\r\n\r\nx";
    CHECK(!response_complete(bare) && response_complete(bare, true));
    CHECK(split_response(bare, r) && r.http_status == 500);

    CHECK(!split_response("garbage", r));
    CHECK(!split_response("HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\nshort", r));
    std::puts("assistant http wire: ok");
    return 0;
}
