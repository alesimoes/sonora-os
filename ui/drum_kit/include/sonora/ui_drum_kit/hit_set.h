// SPDX-License-Identifier: GPL-3.0-or-later
//
// The hits the user picked as audio files, one list per drum: the kit that
// needs no separator and no analysis. Several hits of one drum take turns
// (round robins), in the order added.
#pragma once

#include <string>
#include <vector>

#include "sonora/drumkit/hit_import.h"
#include "sonora/drumkit/kit.h"

namespace sonora::ui_drum_kit {

class HitSet {
public:
    // False, with `why`: not a file, already added, or the drum is full.
    bool add(drumkit::Drum drum, const std::string& path, std::string& why);
    void remove(drumkit::Drum drum, std::size_t index);
    void clear() { kick_.clear(), snare_.clear(); }

    const std::vector<std::string>& files(drumkit::Drum drum) const {
        return drum == drumkit::Drum::Kick ? kick_ : snare_;
    }
    bool empty() const { return kick_.empty() && snare_.empty(); }

    // A kit of everything listed; `changes` says, one line per file, what the
    // import had to change (resampled, cut).
    bool build(const std::string& name, drumkit::DrumKit& kit, std::string& changes, std::string& error) const;

private:
    std::vector<std::string> kick_, snare_;
};

}  // namespace sonora::ui_drum_kit
