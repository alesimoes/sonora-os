// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Guitar Layer's audio plumbing (ADR-0381): one channel at the file's own
// rate (the session's), a stereo file analysed on its mid. Offline only.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sonora::analyze::guitar_layer {

struct Mono {
    std::vector<float> samples;
    double rate = 48000.0;
    // The file's BWF time reference: where on the timeline the bounce began.
    std::uint64_t time_reference = 0;
    std::size_t size() const { return samples.size(); }
};

// The whole file as (L + R) / 2 (a mono file as it is). Non-finite samples
// read as silence.
bool read_mid(const std::string& path, Mono& out, std::string& error);

// RMS of samples [first, last) in dBFS; -200 for silence.
double rms_db(const Mono& m, std::size_t first, std::size_t last);

}  // namespace sonora::analyze::guitar_layer
