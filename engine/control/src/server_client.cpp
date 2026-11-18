// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/server_client.h"

#include <utility>
#include <vector>

#include "sonora/api/wire.h"

namespace sonora {

ServerClient::~ServerClient() {
    if (connected_) server_.detach(id_);
}

bool ServerClient::connect(std::string& error) {
    if (connected_) return true;
    if (!server_.running()) {
        error = "the engine's control thread is not running";
        return false;
    }
    if (!view_.attach(server_.state_block(), server_.state_block_bytes(), error)) return false;
    id_ = server_.attach([](EngineControlServer::Frame) {}, {});
    connected_ = true;
    return true;
}

uint64_t ServerClient::send(const api::CommandRequest& request) {
    if (!connected_) return 0;
    api::CommandRequest r = request;
    r.seq = ++seq_;
    std::string bytes;
    api::wire::encode(r, bytes);
    std::vector<std::string> frames;
    std::string error;
    if (!api::wire::split_frames(bytes, frames, error)) return 0;
    for (std::string& f : frames) server_.deliver(id_, std::move(f));
    return r.seq;
}

}  // namespace sonora
