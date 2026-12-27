// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where each moment of a sung take is heard once its notes are moved in time
// (ADR-0398). Built from a tune edit list: every listed note is held at the
// place the list gives it, with the consonant before it and the release after
// it carried along unstretched, and what is left between them stretches. The
// engine renders through it and the editor draws through it, so both agree.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sonora/api/pitch_tune.h"

namespace sonora::pitch {

class TimeMap {
public:
    // Both strictly increasing from one anchor to the next; linear between.
    struct Anchor {
        int64_t sung = 0;
        int64_t heard = 0;
    };

    TimeMap() = default;  // empty: heard where it was sung
    explicit TimeMap(std::vector<Anchor> anchors) : anchors_(std::move(anchors)) {}

    bool identity() const;
    const std::vector<Anchor>& anchors() const { return anchors_; }
    double sung_at(double heard) const;
    double heard_at(double sung) const;
    // The audio around this moment is moved, not stretched.
    bool rigid_at(double heard) const;

    // The part between two moments of this map, counted from the first.
    TimeMap slice(Anchor from, Anchor to) const;

private:
    std::size_t piece_heard(double heard) const;
    std::vector<Anchor> anchors_;
};

// `notes` count samples of an audio `length` long; nothing before `hold_from`
// or after `hold_to` moves (a region's handles). The map is empty when no note
// is moved. False with `why` when a move would leave a hole or fold the audio.
bool time_map(const api::TuneSpec& notes, uint32_t rate, uint64_t length, uint64_t hold_from,
              uint64_t hold_to, TimeMap& out, std::string& why);

}  // namespace sonora::pitch
