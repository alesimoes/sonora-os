// SPDX-License-Identifier: GPL-3.0-or-later
#include "suite_heads.h"

#include <cstring>
#include <memory>
#include <string>

#include "heads/head_facts.h"
#include "sonora/native/amp.h"

namespace sonora::native::suites::amp_heads {

void table_only_grew(measure::Suite& s) {
    struct Was {
        const char* id;
        float min, max, def;
    };
    static const Was kWas[] = {
        {"bypass", 0, 1, 0},    {"input", -24, 24, 0}, {"output", -24, 12, 0}, {"mix", 0, 100, 100},
        {"normalise", 0, 1, 1}, {"voice", 0, 4, 0},    {"gain", 0, 10, 5},     {"bass", 0, 10, 5},
        {"middle", 0, 10, 5},   {"treble", 0, 10, 5},  {"presence", 0, 10, 5}, {"depth", 0, 10, 5},
        {"master", 0, 10, 5},   {"sag", 0, 100, 30},   {"bright", 0, 1, 0},    {"tight", 20, 300, 20},
        {"gate", -80, -20, -80}};
    static const char* const kWereVoices[] = {"capture", "glass", "tweed", "crown", "molten"};
    const std::unique_ptr<Amp> p = make_amp_plugin();
    const Descriptor& d = p->descriptor();
    int moved = 0;
    for (std::uint32_t i = 0; i < sizeof kWas / sizeof kWas[0]; ++i) {
        const ParamInfo& now = d.params[i];
        const bool longer = std::strcmp(now.id, "voice") == 0;  // choices were appended
        moved += std::strcmp(now.id, kWas[i].id) != 0 || now.min != kWas[i].min || now.def != kWas[i].def ||
                 (longer ? now.max < kWas[i].max : now.max != kWas[i].max);
    }
    for (std::uint32_t i = 0; i < 5; ++i) moved += std::strcmp(d.params[amp::kVoice].choices[i], kWereVoices[i]) != 0;
    s.check("parameters from before the heads that moved", moved, 0.0, moved == 0, "");
    int strays = 0;
    for (std::uint32_t h = 0; h < amp::kHeadCount; ++h)
        strays += std::strcmp(d.params[amp::kVoice].choices[amp::kFirstHead + h], amp::kHeads[h].name) != 0;
    s.check("heads whose choice is another's name", strays, 0.0, strays == 0, "");
}

}  // namespace sonora::native::suites::amp_heads
