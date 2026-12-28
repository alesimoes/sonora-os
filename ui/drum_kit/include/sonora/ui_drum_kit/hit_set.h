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
    void clear() {
        for (auto& list : files_) list.clear();
    }

    const std::vector<std::string>& files(drumkit::Drum drum) const {
        return files_[drumkit::drum_index(drum)];
    }
    bool empty() const {
        for (const auto& list : files_)
            if (!list.empty()) return false;
        return true;
    }

    // A kit of everything listed; `changes` says, one line per file, what the
    // import had to change (resampled, cut).
    bool build(const std::string& name, drumkit::DrumKit& kit, std::string& changes, std::string& error) const;

private:
    std::vector<std::string> files_[drumkit::kDrumCount];
};

}  // namespace sonora::ui_drum_kit
