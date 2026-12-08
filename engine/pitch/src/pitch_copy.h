// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the `pitch` and `tune` verbs of sample.edit share: finding the region,
// the gain line moved into the copy's frames, the copy's exclusive create and
// its write. engine/pitch's own; not part of the module's API. Control thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/pitch/shifter.h"
#include "sonora/wav_writer.h"

namespace sonora::pitch_copy {

inline constexpr const char* kNothing = "; nothing was edited";
inline constexpr model::Frames kBlock = 4096;
// Header, chunk padding and the file system's own rounding.
inline constexpr std::uint64_t kFileSlackBytes = 1u << 20;

struct Found {
    const model::TrackEdit* track = nullptr;
    const model::Playlist* playlist = nullptr;
    const model::Region* region = nullptr;
};

Found find_region(const model::Snapshot& now, model::Id id);

// The gain line in the copy's frames, which start `s0` later: the points
// before the copy fold into one at frame 0 holding their level there.
std::vector<model::GainPoint> shifted_line(const std::vector<model::GainPoint>& line,
                                           model::Frames s0);

bool write_window(WavWriter& writer, const pitch::Planar& audio, bool clamp);

// Opens "<track>_pitch_NN.wav" with exclusive create: an existing name is
// never touched, the next number is tried.
bool open_copy(WavWriter& writer, const std::string& dir, const std::string& track,
               const model::Snapshot& now, std::uint16_t nch, WavWriter::Format format,
               std::uint64_t origin, std::string& file, std::string& why);

}  // namespace sonora::pitch_copy
