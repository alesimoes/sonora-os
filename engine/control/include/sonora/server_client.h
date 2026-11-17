// SPDX-License-Identifier: GPL-3.0-or-later
//
// ServerClient: api::EngineControl for a driver that runs inside the engine
// process, on the server's own control thread (ADR-0124 amendment of
// 2026-11-15: the LTC chase). It attaches to an EngineControlServer that is
// already running, as any client does, and reads the server's state block
// directly. Requests go through the wire codec and the server's queue, so
// they meet the same checks as an interface's; what the server says back is
// dropped, because the driver acts on the published transport alone.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/api/engine_control.h"
#include "sonora/engine_control_server.h"

namespace sonora {

class ServerClient final : public api::EngineControl {
public:
    explicit ServerClient(EngineControlServer& server) : server_(server) {}
    ~ServerClient() override;
    ServerClient(const ServerClient&) = delete;
    ServerClient& operator=(const ServerClient&) = delete;

    // Attaches; fails while the server is not running.
    bool connect(std::string& error) override;
    bool connected() const { return connected_; }
    const api::Hello& hello() const override { return hello_; }
    uint64_t send(const api::CommandRequest& request) override;
    // A driver in the engine sends commands only.
    uint64_t send(const api::ParameterChange&) override { return 0; }
    uint64_t send(const api::PluginParameterChange&) override { return 0; }
    uint64_t submit(const api::ModelRequest&) override { return 0; }
    void poll(api::Inbox&) override {}
    api::StateView& state() override { return view_; }

private:
    EngineControlServer& server_;
    EngineControlServer::ClientId id_ = 0;
    api::Hello hello_;
    api::StateView view_;
    uint64_t seq_ = 0;
    bool connected_ = false;
};

}  // namespace sonora
