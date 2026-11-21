// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real HttpTransport (ADR-0155 §6, ADR-0307 §6): one POST over https,
// one overall deadline, no retry. The certificate chain and the host name
// are always verified; there is no switch to turn that off. A build without
// OpenSSL (no SONORA_ASSISTANT_TLS) answers TransportStatus::NoTls before it
// opens a socket, and a plain http:// endpoint is refused the same way: the
// key never travels in clear text, not even to loopback.
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "sonora/assistant/http_transport.h"

namespace sonora::assistant {

// The one endpoint the appliance talks to (ADR-0307 §6).
constexpr const char* kMessagesEndpoint = "https://api.anthropic.com/v1/messages";

// A reply larger than this is a broken or hostile server, not a plan.
constexpr std::size_t kMaxResponseBytes = 1024 * 1024;

struct TransportConfig {
    std::string url = kMessagesEndpoint;
    int timeout_ms = 30000;  // whole call: connect, handshake, send, full response
    std::string key_header = "x-api-key";
    std::vector<std::pair<std::string, std::string>> headers = {
        {"anthropic-version", "2023-06-01"}};
    std::function<void(const std::string&)> log;  // never receives the key
    // Trust anchors in PEM. Empty = the system CA bundle, which is what the
    // product uses. A file here replaces the bundle, it does not relax the
    // check: chain and host name are verified against it all the same. It
    // exists so a test can stand up a server the client is able to trust.
    std::string ca_file;
};

// True when this build can make an https call at all.
bool tls_available() noexcept;

class SocketTransport final : public HttpTransport {
public:
    explicit SocketTransport(TransportConfig cfg) : cfg_(std::move(cfg)) {}
    TransportStatus post(const Request& request, const std::string& key,
                         Response& out) override;

private:
    TransportConfig cfg_;
};

}  // namespace sonora::assistant
