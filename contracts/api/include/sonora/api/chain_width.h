// SPDX-License-Identifier: GPL-3.0-or-later
//
// The width of an insert chain, insert by insert (ADR-0367, protocol 122):
// the one rule the engine's live hosting and offline render, its AddInsert
// check, the fake engine and the UI's chooser apply. The plugin host does
// not include it: it runs the widths the engine's channel header names.
//
// A chain carries a running width w, starting at the track's channels. For
// each insert in slot order:
//   - the plugin runs at w (w in and w out, or mono run once per side): w
//     stays;
//   - the track is mono, w is still 1, and the plugin widens (1 in and 2
//     out, or 2 in and 2 out and declared `widen`): w becomes 2 for the rest
//     of the chain;
//   - anything else is refused at that insert (ChannelMismatch), and so is a
//     second widening plugin in a mono track's chain (v1, no mid-sum rule).
// A stereo track never widens. A shape with 0 in or 0 out (the catalog does
// not know it yet) keeps w: the host judges it at its start.
//
// Control thread only: it allocates its result.
#pragma once

#include <cstdint>
#include <vector>

namespace sonora::api {

struct InsertShape {
    uint32_t inputs = 0;
    uint32_t outputs = 0;
    bool widen = false;   // PluginInfo::widen as the descriptor declares it
};

// Mono in, stereo out: by its ports, or a 2-in/2-out plugin declared safe to
// feed the same signal on both inputs.
inline bool shape_widens(const InsertShape& s) {
    return (s.inputs == 1 && s.outputs == 2) || (s.widen && s.inputs == 2 && s.outputs == 2);
}

// The channels a widening insert is run at: its own two inputs, fed the mono
// signal twice, or its one input.
inline uint16_t widening_run_channels(const InsertShape& s) { return s.inputs == 2 ? 2 : 1; }

inline bool shape_runs_at(const InsertShape& s, uint16_t w) {
    if (s.inputs == 0 || s.outputs == 0) return true;
    return (s.inputs == w && s.outputs == w) || (s.inputs == 1 && s.outputs == 1);
}

enum class WidthStep : uint8_t { Keep, Widen, Refuse };

// One insert: what it does to a chain that is `w` wide at its input, on a
// track of `track_channels`, `widened` when an earlier insert widened it.
inline WidthStep width_step(uint16_t track_channels, uint16_t w, bool widened, const InsertShape& s) {
    if (track_channels == 1 && shape_widens(s)) {
        if (widened) return WidthStep::Refuse;
        return w == 1 ? WidthStep::Widen : WidthStep::Refuse;
    }
    return shape_runs_at(s, w) ? WidthStep::Keep : WidthStep::Refuse;
}

struct ChainWidth {
    // The width at each insert's output, one per insert; past `refused` the
    // entries are the width the chain had there (the refused insert is out
    // of the chain, as the hosting leaves it).
    std::vector<uint16_t> widths;
    int32_t refused = -1;      // the first insert refused, -1 for none
    uint16_t out_channels = 0; // the chain's output: what the fader reads
    int32_t widened_at = -1;   // the insert that made the chain stereo, -1 for none
};

// Every insert: a refused one is left out and the walk goes on, as the
// hosting starts the rest of the chain without it.
inline ChainWidth chain_width(uint16_t track_channels, const std::vector<InsertShape>& inserts) {
    ChainWidth r;
    uint16_t w = track_channels;
    for (std::size_t i = 0; i < inserts.size(); ++i) {
        switch (width_step(track_channels, w, r.widened_at >= 0, inserts[i])) {
            case WidthStep::Widen:
                w = 2;
                r.widened_at = static_cast<int32_t>(i);
                break;
            case WidthStep::Refuse:
                if (r.refused < 0) r.refused = static_cast<int32_t>(i);
                break;
            case WidthStep::Keep: break;
        }
        r.widths.push_back(w);
    }
    r.out_channels = w;
    return r;
}

}  // namespace sonora::api
