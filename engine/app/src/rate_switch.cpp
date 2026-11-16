// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/rate_switch.h"

#include <cstdlib>
#include <cstring>

namespace sonora {

void release_server_rate(ServerRate& server) {
    std::string ignored;
    server.force(0, ignored);
    server.allow_session_rates(false, ignored);
}

void RateSwitch::put_back() {
    std::string ignored;
    if (hooks_.forced_at_start != 0) {
        hooks_.server->force(hooks_.forced_at_start, ignored);
    } else {
        release_server_rate(*hooks_.server);
    }
    switching_.store(false, std::memory_order_release);
}

bool RateSwitch::request(uint32_t rate, std::string& why) {
    if (hooks_.server == nullptr) {
        restart_rate_.store(rate, std::memory_order_release);
        return true;
    }
    // Before the server moves: the stream it stops is this switch's.
    switching_.store(true, std::memory_order_release);
    const bool watching = hooks_.streaming && hooks_.streaming();
    std::string err;
    if (!hooks_.server->allow_session_rates(true, err) || !hooks_.server->force(rate, err)) {
        put_back();
        why = "the audio server could not be asked to run at " + std::to_string(rate) +
              " Hz: " + err;
        return false;
    }
    // The stream stopping says the graph changed, not to what: the graph is
    // asked as a new client sees it until it answers the rate or the wait
    // ends. The settings metadata holds what was asked, not what runs.
    bool there = !watching && !hooks_.runs_at;
    for (int i = 0; i < hooks_.steps && !there; ++i) {
        const bool stopped = !watching || (hooks_.stopped && hooks_.stopped());
        there = stopped && (!hooks_.runs_at || hooks_.runs_at(rate));
        if (!there && hooks_.pause) hooks_.pause();
    }
    if (!there) {
        put_back();
        why = "the audio server stayed at " + std::to_string(hooks_.running_rate) +
              " Hz and did not move to " + std::to_string(rate) + " Hz";
        return false;
    }
    restart_rate_.store(rate, std::memory_order_release);
    return true;
}

std::vector<std::string> restart_arguments(const std::vector<std::string>& args, uint32_t rate) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i > 0 && args[i] == "--rate") {
            ++i;
            continue;
        }
        out.push_back(args[i]);
    }
    out.push_back("--rate");
    out.push_back(std::to_string(rate));
    return out;
}

uint32_t forced_rate_from(const char* env) {
    if (env == nullptr || *env == '\0' || std::strlen(env) > 6) return 0;
    uint32_t value = 0;
    for (const char* c = env; *c != '\0'; ++c) {
        if (*c < '0' || *c > '9') return 0;
        value = value * 10 + static_cast<uint32_t>(*c - '0');
    }
    return value;
}

}  // namespace sonora
