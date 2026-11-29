// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the chain edit tests share (ADR-0012, amendment of 2026-11-29): the
// server on real plug-in hosts, which inserts run, and the largest step
// between neighbouring samples, the measure of a click.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "heard_rig.h"
#include "sonora/api/state_block.h"

namespace chain_edit {

struct Args {
    std::string host, scenario;
    std::vector<std::string> bundles;
};

inline Args parse(int argc, char** argv) {
    Args a;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (std::strcmp(argv[i], "--host") == 0) a.host = argv[i + 1];
        else if (std::strcmp(argv[i], "--bundle") == 0) a.bundles.push_back(argv[i + 1]);
        else if (std::strcmp(argv[i], "--scenario") == 0) a.scenario = argv[i + 1];
    }
    return a;
}

inline mix_move::fs::path temp(const char* name) {
    const auto d = mix_move::fs::temp_directory_path() / name;
    mix_move::fs::remove_all(d);
    return d;
}

inline sonora::EngineControlServer::Options hosted(const Args& a) {
    sonora::EngineControlServer::Options opts;
    opts.plugin_host = a.host;
    opts.plugin_bundles = a.bundles;
    opts.plugin_scan_at_start = false;
    return opts;
}

// Track 0's insert slots whose host is up and collecting, as a mask.
inline uint32_t running(mix_move::Rig& rig) {
    const auto t = rig.engine->state().track(0);
    uint32_t mask = 0;
    for (uint32_t s = 0; s < sonora::api::kInsertSlots; ++s) {
        if ((t.inserts[s].flags & sonora::api::kInsertRunning) != 0) mask |= 1u << s;
    }
    return mask;
}

inline bool up(mix_move::Rig& rig, heard::Player& play) {
    return play.until(
               [&](heard::Player&) {
                   return running(rig) != 0 && rig.engine->state().track(0).latency_frames != 0;
               },
               8000) > 0;
}

// The largest step between neighbouring samples, across block edges too.
struct Steps {
    float before = 0.0f;
    bool have_before = false;
    float operator()(const std::vector<float>& block) {
        float worst = 0.0f;
        for (const float x : block) {
            if (have_before) worst = std::max(worst, std::fabs(x - before));
            before = x;
            have_before = true;
        }
        return worst;
    }
};

// A second of the chain playing undisturbed: the signal's own largest step
// and its level. A crossfade across one block between two streams anywhere
// in the signal's range adds at most 2 x level / block to a step; a tenth
// more for rounding. A hard splice is a step of the order of the level.
struct Limit {
    float own = 0.0f, level = 0.0f;
    float value() const { return own + 1.1f * 2.0f * level / static_cast<float>(mix_move::kQuantum); }
};

inline bool measure(heard::Player& play, Steps& step, Limit& limit) {
    for (int n = 0; n < 375; ++n) {
        if (!play.block()) return false;
        limit.own = std::max(limit.own, step(play.left));
        limit.level = std::max(limit.level, heard::peak(play.left));
    }
    return limit.own > 0.0f;
}

}  // namespace chain_edit
