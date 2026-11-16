// SPDX-License-Identifier: GPL-3.0-or-later
#include "ptx_overlap.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sonora::interchange {
namespace {

// Clips on the track whose start equals another clip's start (each one counts).
std::size_t same_start_clips(const PtxTrack& t) {
    std::vector<std::uint64_t> starts;
    starts.reserve(t.regions.size());
    for (const auto& r : t.regions) starts.push_back(r.start_samples);
    std::sort(starts.begin(), starts.end());
    std::size_t n = 0;
    for (std::size_t i = 0; i < starts.size();) {
        std::size_t j = i + 1;
        while (j < starts.size() && starts[j] == starts[i]) ++j;
        if (j - i > 1) n += j - i;
        i = j;
    }
    return n;
}

}  // namespace

void flag_same_start_clips(PtxDocument& doc) {
    std::string tracks;
    std::size_t total = 0;
    for (const auto& t : doc.tracks) {
        const std::size_t n = same_start_clips(t);
        if (n == 0) continue;
        total += n;
        if (!tracks.empty()) tracks += ", ";
        tracks += "'" + t.name + "' (" + std::to_string(n) + ")";
    }
    if (total == 0) return;
    doc.approximated.push_back(
        std::to_string(total) +
        " clips start on the same sample as another clip on their track, which Pro Tools "
        "does not allow; the decoder may have read crossfades as clips from other tracks. "
        "These were kept, as no track owns one over another; check " +
        tracks + ". An AAF export from Pro Tools avoids this.");
}

}  // namespace sonora::interchange
