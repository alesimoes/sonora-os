// SPDX-License-Identifier: GPL-3.0-or-later
//
// The phone page's stats lines, kept for whoever debugs a stutter later
// (ADR-0361 section 9): one file, mode 0600, in the user's cache directory,
// never larger than a cap (the full one is moved to `.1`, the older one
// dropped). Called on the helper's loop, which the audio never waits for: the
// tap has its own ring and every listener seconds of queue.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace sonora::phone {

// $XDG_CACHE_HOME/sonora/phone-stats.log, else under $HOME/.cache; empty when
// neither is set.
std::string default_stats_path();

class StatsLog {
public:
    StatsLog(std::string path, std::size_t max_bytes = 256 * 1024, uint64_t min_gap_ns = 1'000'000'000);

    // Appends "<UTC time> <line>\n". A line sooner than `min_gap_ns` after the
    // last is dropped: anyone holding the address could otherwise fill a disk.
    // False when nothing was written.
    bool append(const std::string& line, uint64_t now_ns);

private:
    void rotate_if_full();

    std::string path_;
    std::size_t max_bytes_;
    uint64_t min_gap_ns_;
    uint64_t last_ns_ = 0;
    bool wrote_ = false;
};

}  // namespace sonora::phone
