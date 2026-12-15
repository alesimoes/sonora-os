// SPDX-License-Identifier: GPL-3.0-or-later
//
// The control-socket EngineLink: the same local socket and framing as the
// interface (common/platform ipc.h, api/wire.h). Connects lazily, reads the
// engine's Hello (refusing a protocol it does not speak, as the interface
// does), then sends one CommandRequest at a time and waits for the reply
// with its sequence number; events and model updates in between are not
// the server's and are dropped.
//
// The per-launch token is never held here: it travels inside agent.begin's
// argument (bridge/agent_session.h), and nothing here logs an argument.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/api/wire.h"
#include "engine_link.h"

namespace sonora::platform {
class ControlChannel;
}

namespace sonora::agent::bridge {

class SocketEngineLink final : public EngineLink {
public:
    struct Options {
        std::string endpoint;            // empty: the platform default
        int hello_timeout_ms = 2000;
        // Past the engine's own 120 s on a measure render, so that its
        // refusal arrives and the job survives.
        int reply_timeout_ms = 150000;
    };

    explicit SocketEngineLink(Options options);
    ~SocketEngineLink() override;

    bool ensure_connected() override;
    bool has_capability(std::string_view name) const override;
    Reply request(const char* command, const std::string& argument, std::string& text) override;

    // Why the last connection attempt or request failed; never an argument.
    const std::string& last_error() const { return last_error_; }

private:
    enum class Got { Message, Timeout, Lost };
    Got next_message(int timeout_ms, std::string& message);
    bool greet();
    void drop(const std::string& why);

    Options opts_;
    std::unique_ptr<platform::ControlChannel> channel_;
    api::wire::Reassembler reassembler_;
    std::vector<std::string> capabilities_;
    bool greeted_ = false;
    uint64_t next_seq_ = 1;
    std::string last_error_;
};

}  // namespace sonora::agent::bridge
