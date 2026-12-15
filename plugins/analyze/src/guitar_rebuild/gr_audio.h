// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stereo audio plumbing for Guitar Rebuild (ADR-0379): every measure is taken
// at 48 kHz on two channels, a mono file being both. Offline only; allocates.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace sonora::analyze::guitar_rebuild {

constexpr double kRate = 48000.0;

struct StereoBuffer {
    std::vector<float> l, r;
    double rate = kRate;
    std::size_t frames() const { return l.size(); }
};

// Frames [first_s, last_s) of a WAV (last_s <= 0: to the end), resampled to
// kRate. A mono file gives r == l. Non-finite samples read as silence.
bool read_wav_stereo(const std::string& path, double first_s, double last_s, StereoBuffer& out, std::string& error);

// The first `seconds` of a buffer (a longer one is cut; a shorter one stays).
void keep_first_seconds(StereoBuffer& b, double seconds);

// The `seconds` with the most energy, whole seconds apart (a longer buffer is
// cut to it; a shorter one stays). Silence at the start must not be what is
// measured.
void keep_loudest_seconds(StereoBuffer& b, double seconds);

}  // namespace sonora::analyze::guitar_rebuild
