// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio the Drum Kit Maker cuts from (ADR-0400): the file at its own rate,
// because clipping is only visible on the untouched samples, and a mono 48 kHz
// copy, the rate and layout of a kit. Offline only; allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sonora::analyze::drumkit_extract {

struct Audio {
    std::uint32_t rate = 0;
    int channels = 0;
    std::vector<float> interleaved;  // at `rate`
    std::vector<float> mono;         // at 48 kHz

    std::int64_t frames() const {
        return channels == 0 ? 0 : static_cast<std::int64_t>(interleaved.size() / static_cast<std::size_t>(channels));
    }
};

// A song, not a whole live set: the detector holds the file in memory.
constexpr double kMaxSourceSeconds = 1200.0;

// Fills `mono` from `rate`, `channels` and `interleaved`. Non-finite samples
// become zero first, so nothing downstream has to ask.
bool finish_audio(Audio& a, std::string& error);

// Mono or stereo WAV.
bool load_audio(const std::string& path, Audio& a, std::string& error);

// 32-bit float WAV. Replaces `path`: only for files the command owns.
bool write_audio(const std::string& path, std::uint32_t rate, int channels, const std::vector<float>& interleaved,
                 std::string& error);

// The longest run of samples pinned at the local ceiling in
// [begin48, begin48 + len48), over the channels, read at the file's own rate.
// 0 when the segment stays under -6 dBFS: a quiet flat top is not clipping.
std::uint32_t flat_top_run(const Audio& a, std::size_t begin48, std::size_t len48);

}  // namespace sonora::analyze::drumkit_extract
