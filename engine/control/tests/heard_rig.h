// SPDX-License-Identifier: GPL-3.0-or-later
//
// Blocks run one at a time on mix_move::Rig, each one's left output kept, so
// a test or a bench can say in which block a change was heard. The rig's
// sources never hold a zero sample and each block of one peaks near
// kSourcePeak, so silence and level are both read from a single block.
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <thread>
#include <vector>

#include "mix_move_rig.h"

namespace heard {

// write_source(): 0.25 * k / 101 - 0.1 for k in 0..100.
constexpr float kSourcePeak = 0.25f * 100.0f / 101.0f - 0.1f;

inline float peak(const std::vector<float>& v) {
    float p = 0.0f;
    for (const float x : v) p = std::max(p, std::fabs(x));
    return p;
}

// The test bundle's mono plug-in with a "gain" in dB (-90 .. 24) and 100
// frames of look-ahead.
constexpr const char* kGainPlugin = "urn:sonora:test#lookahead";
// Its mono plug-in with a linear "gain" (0 .. 1) and no latency port.
constexpr const char* kLinearGainPlugin = "urn:sonora:test#worker";

inline sonora::model::AddInsert gain_insert(sonora::model::Id track, sonora::model::Id insert,
                                            uint8_t slot, float gain,
                                            const char* plugin = kGainPlugin) {
    sonora::model::AddInsert op;
    op.track = track;
    op.insert = insert;
    op.slot = slot;
    op.plugin = sonora::model::PluginRef{sonora::model::PluginFormat::Lv2, plugin, plugin, "test"};
    op.params = {{"gain", gain}};
    return op;
}

// It on slot A of `track` of a document not yet given to a server. The
// insert's id, 0 when the model refuses it.
inline sonora::model::Id add_gain_insert(sonora::model::Snapshot& s, std::size_t track,
                                         float gain, const char* plugin = kGainPlugin) {
    const sonora::model::AddInsert op =
        gain_insert(s.edit->tracks[track]->id, s.next_id, 0, gain, plugin);
    sonora::model::Snapshot after;
    std::string why;
    if (!sonora::model::apply(s, sonora::model::Operation{op}, after, why)) {
        std::fprintf(stderr, "  the insert was refused: %s\n", why.c_str());
        return 0;
    }
    s = after;
    return op.insert;
}

struct Player {
    mix_move::Rig& rig;
    // A block every quantum of real time, which a plug-in host on its own
    // clock needs to answer each one; false runs them back to back.
    bool paced = false;
    std::vector<float> left;   // the last block's output 0
    uint64_t blocks = 0;
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();

    explicit Player(mix_move::Rig& r, bool pace = false) : rig(r), paced(pace) {}

    bool block() {
        // The window is 0.1 s, 37 blocks: the reader is given its turn
        // well inside it, so no block plays a chunk that is not there.
        if (blocks % 8 == 0 && !rig.reader_turn()) return false;
        if (paced) {
            // A whole quantum after the block before, however long the
            // caller or the reader took: two blocks back to back are one
            // the host had no time to answer, played as silence.
            std::this_thread::sleep_until(
                last + std::chrono::nanoseconds(1000000000ull * mix_move::kQuantum / mix_move::kRate));
            last = std::chrono::steady_clock::now();
        }
        left.clear();
        if (rig.audio.run_blocks(1) != 1) return false;
        ++blocks;
        rig.drain(0, &left);
        rig.drain(1);
        return true;
    }

    // Blocks run until `pred(*this)` holds for the one just run: 1 when the
    // first does, -1 when `bound` blocks went by without it.
    template <typename Pred>
    int until(Pred pred, int bound) {
        for (int n = 1; n <= bound; ++n) {
            if (!block()) return -1;
            if (pred(*this)) return n;
        }
        return -1;
    }
};

}  // namespace heard
