// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the two ways a track is printed share (render_in_place.cpp on the live
// chain, render_in_place_offline.cpp in hosts of the render's own): the
// file being written and how it ended. The worker's while it runs.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "sonora/model/model.h"
#include "sonora/render_in_place.h"
#include "sonora/wav_writer.h"

namespace sonora {

inline const model::TrackEdit* render_track_of(const model::Snapshot& s, model::Id id,
                                               std::size_t* index) {
    for (std::size_t i = 0; i < s.edit->tracks.size(); ++i) {
        if (s.edit->tracks[i]->id == id) {
            if (index != nullptr) *index = i;
            return s.edit->tracks[i].get();
        }
    }
    return nullptr;
}

struct RenderInPlace::Run {
    // Opens the first free "<track>_<kind>_NN.wav" in Audio Files.
    bool open(const std::string& session_dir, const RenderRequest& request,
              const std::string& track_name, uint32_t rate, std::string& error);
    // Closed and removed; nothing names it any more.
    void discard();

    WavWriter writer;
    std::string path;
    std::string file;
    uint16_t channels = 1;
    uint64_t length = 0;          // frames the file keeps
    uint64_t lead = 0;            // frames rolled before the range starts
    RenderResult result;
    std::string error;
    bool cancelled = false;
    uint64_t playback_misses_before = 0;
};

}  // namespace sonora
