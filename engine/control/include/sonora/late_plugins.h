// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plug-in blocks that came back too late to be played, while the transport
// rolls (ADR-0391). The host processes run apart from the audio thread, which
// never waits: a late block is a gap in that strip, and whatever was already
// inside a plug-in with latency comes out a block late. The plug-in client
// counts them per chain; this adds them up for the real-time bounce's dropout
// count and for one notice after each roll. Control thread only.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "sonora/model/model.h"

namespace sonora {

// The late blocks of a strip's chain over its present host's life.
struct LateChain {
    model::Id strip = 0;
    uint64_t blocks = 0;
};

class LatePluginWatch {
public:
    // The chains as they are now. What a chain had when it is first seen is
    // not counted: its host was starting. A count below the last one is a new
    // host's, and all of it is new. Counted only while `rolling`: stopped,
    // nothing is being heard or printed.
    void sample(bool rolling, const std::vector<LateChain>& chains);
    // Every block counted; only rises.
    uint64_t total() const { return total_; }
    // The strips late during the roll that has just ended, most blocks first;
    // empty while rolling, and once taken.
    std::vector<LateChain> take_roll();
    // Another session opened: its strips may reuse the ids.
    void forget();

private:
    std::map<model::Id, uint64_t> seen_;
    std::map<model::Id, uint64_t> roll_;
    uint64_t total_ = 0;
    bool rolling_ = false;
};

// The notice for take_roll()'s strips by name; empty when there are none.
std::string late_plugins_notice(const std::vector<std::pair<std::string, uint64_t>>& strips);

}  // namespace sonora
