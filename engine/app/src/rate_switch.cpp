// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/rate_switch.h"

#include <cstdlib>
#include <cstring>

namespace sonora {

bool RateSwitch::request(uint32_t rate, std::string& why) {
    if (hooks_.server == nullptr) {
        restart_rate_.store(rate, std::memory_order_release);
        return true;
    }
    // Before the server moves: the stream it stops is this switch's.
    switching_.store(true, std::memory_order_release);
    const bool watching = hooks_.streaming && hooks_.streaming();
    std::string err;
    if (!hooks_.server->force(rate, err)) {
        switching_.store(false, std::memory_order_release);
        why = "the audio server could not be asked to run at " + std::to_string(rate) +
              " Hz: " + err;
        return false;
    }
    if (watching) {
        bool moved = false;
        for (int i = 0; i < hooks_.steps && !moved; ++i) {
            moved = hooks_.stopped && hooks_.stopped();
            if (!moved && hooks_.pause) hooks_.pause();
        }
        if (!moved) {
            std::string ignored;
            hooks_.server->force(hooks_.forced_at_start, ignored);
            switching_.store(false, std::memory_order_release);
            why = "the audio server stayed at " + std::to_string(hooks_.running_rate) +
                  " Hz and did not move to " + std::to_string(rate) +
                  " Hz; its allowed rates (clock.allowed-rates) must include it";
            return false;
        }
    }
    // With no stream to watch the server takes the rate when the engine
    // that comes back opens it; that engine says so if it did not.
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
