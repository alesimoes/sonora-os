// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0305: the offline-inserts capability is its own word, and which
// catalog entries can render offline: every native kind, never a Wine bridge.
#include <cstdio>
#include <cstring>
#include <string>

#include "sonora/api/bounce.h"
#include "sonora/api/bounce_offline.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

using namespace sonora::api;

int main() {
    CHECK(std::strcmp(kCapabilityBounceOfflineInserts, "mix.bounce.offline_inserts") == 0);
    CHECK(std::strcmp(kCapabilityBounceOfflineInserts, kCapabilityBounceRange) != 0);
    CHECK(std::strcmp(kCapabilityBounceOfflineInserts, kCapabilityBounce) != 0);

    PluginInfo lv2;
    lv2.format = PluginFormat::Lv2;
    lv2.name = "Channel EQ";
    std::string why;
    CHECK(plugin_offline_ok(lv2, why) && why.empty());

    PluginInfo vst3 = lv2;
    vst3.format = PluginFormat::Vst3;
    CHECK(plugin_offline_ok(vst3, why) && why.empty());

    PluginInfo wine = vst3;
    wine.name = "Old Reverb";
    wine.bridge = PluginBridge::Yabridge;
    CHECK(!plugin_offline_ok(wine, why));
    CHECK(why == "'Old Reverb' runs in real time only");

    // The argument is unchanged: mode=offline is the same word either way.
    BounceOptions o;
    BounceOptions back;
    std::string err;
    CHECK(parse_bounce_argument(format_bounce_argument(o), back, err));
    CHECK(back.mode == BounceMode::Offline);
    std::printf("bounce_offline_wire: all passed\n");
    return 0;
}
