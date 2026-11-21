// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference file and the region of it a match uses, as the Tone Match
// windows share them (docs/design/tone-match.md section 2.2, tone-match-drum.md
// section 7.1 and 7.2): a file that must open as audio, a region of 5 to 30 s
// that never leaves the file, a suggestion, a confirmation. The drum window
// uses this class; the guitar model carries its own copy of the same rules
// and moves onto this one in a follow-up refactor (a refactor never shares a
// PR with a feature).
#pragma once

#include <string>

#include "sonora/ui_tone_match/reference_probe.h"

namespace sonora::ui_tone_match {

class ReferenceRegion {
public:
    // A new file replaces the old one and clears the region.
    void load(ReferenceInfo info);
    void clear();

    bool has_file() const { return have_; }
    bool file_ok() const { return have_ && info_.ok; }
    // Opens as audio and is at least the 5 s minimum long.
    bool usable() const;
    bool confirmed() const { return confirmed_; }
    bool suggested() const { return usable() && !confirmed_; }
    bool silent() const;

    // Each returns true when the region changed (a result made from the old
    // one is then stale).
    bool suggest();
    bool confirm();
    // A handle stops at its limit (5 s minimum, 30 s maximum, the file's
    // edges) and never pushes the other; dragging confirms the region.
    bool drag_start(double seconds);
    bool drag_end(double seconds);

    const ReferenceInfo& info() const { return info_; }
    double start_s() const { return start_; }
    double end_s() const { return end_; }
    double length_s() const { return end_ - start_; }
    // "Region 20.0 s  (5.0 to 30.0 s)"; empty when there is no usable file.
    std::string text() const;

private:
    ReferenceInfo info_;
    bool have_ = false;
    double start_ = 0.0, end_ = 0.0;
    bool confirmed_ = false;
};

// "%.1f" of a number, shared by the windows' readouts.
std::string fixed1(double v);

}  // namespace sonora::ui_tone_match
