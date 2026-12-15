// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0380 U2: an InterfaceCommand from the engine runs its id on the
// interface with its target and argument, after the poll; a non-relayed id
// or a malformed event runs nothing.
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "agent_ui_relay.h"
#include "sonora/api/agent_ui_relay.h"

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

using namespace sonora;

int main() {
    struct Ran {
        std::string command;
        int target;
        std::string argument;
    };
    std::vector<Ran> ran;
    std::vector<std::function<void()>> queued;
    const auto sink = ui::interface_command_sink(
        [&](const std::string& c, int t, const std::string& a) {
            ran.push_back({c, t, a});
            return true;
        },
        [&](std::function<void()> f) { queued.push_back(std::move(f)); });

    sink(api::interface_command_event({"track.height", "large", 2}, 1));
    sink(api::interface_command_event({"zoom.fit_session", "", -1}, 1));
    // Deferred: nothing runs while the adapter delivers.
    CHECK(ran.empty() && queued.size() == 2);
    for (auto& f : queued) f();
    CHECK(ran.size() == 2);
    if (ran.size() == 2) {
        CHECK(ran[0].command == "track.height" && ran[0].target == 2 && ran[0].argument == "large");
        CHECK(ran[1].command == "zoom.fit_session" && ran[1].target == -1 && ran[1].argument.empty());
    }

    queued.clear();
    sink(api::interface_command_event({"track.delete", "", 0}, 1));
    api::EngineEvent notice;
    notice.text = "zoom.in";
    sink(notice);
    CHECK(queued.empty());

    if (failures != 0) return 1;
    std::puts("ui_agent_ui_relay: ok");
    return 0;
}
