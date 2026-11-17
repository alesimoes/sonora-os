// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// One stereo-pair rule for the AAF and .ptx import and for Combine to Stereo
// (ADR-0279 section 1), so an import and an edit fold the same pairs.
// Standard library only; never reached from the audio thread.

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace sonora::model {

// How far apart, in samples, the two sides' clip start, length and
// misplacement may be and still fold (#916). The only copy of this number.
inline constexpr std::int64_t kStereoFoldTolerance = 32;

// True when `left` and `right` read as the two sides of one track: equal
// names, or the same stem once a side marker is taken off each ("X.L"/"X.R",
// "X L"/"X R", "XL"/"XR", "Guit RIF L"/"Guit Rif R"; the stems may differ by
// one character, as "Teclado distL.L"/"Teclado Disto R.R" do). `stem` is the
// track's name without the marker. The caller still checks the clips line up:
// a name alone never folds two tracks.
bool stereo_names_pair(const std::string& left, const std::string& right, std::string& stem);

// A clip's place on the timeline, in samples.
struct StereoSpan {
    std::int64_t start = 0;
    std::int64_t length = 0;
    std::int64_t source_offset = 0;
};

struct StereoMatch {
    std::vector<std::pair<std::size_t, std::size_t>> pairs;  // (left index, right index)
    std::vector<std::size_t> lone_left;
    std::vector<std::size_t> lone_right;
    // Largest |(r.source_offset - r.start) - (l.source_offset - l.start)|
    // over the pairs: how far one side's audio slid against the other's.
    std::int64_t max_misplacement = 0;
};

// Pairs each left span with the closest-starting unused right span whose
// start, length and misplacement are each within `tolerance` of its own. The
// order of the inputs does not matter; the indices refer to them.
StereoMatch match_stereo_spans(const std::vector<StereoSpan>& left,
                               const std::vector<StereoSpan>& right,
                               std::int64_t tolerance = kStereoFoldTolerance);

struct StereoPartner {
    std::size_t left = 0;  // indices into the names
    std::size_t right = 0;
    std::string stem;
};

// Pairs every left-marked name with the nearest unpaired right-marked name of
// the same stem anywhere in the list, not only the next one. Equal names are
// not paired here: without a marker nothing says which side is which.
std::vector<StereoPartner> find_stereo_partners(const std::vector<std::string>& names);

}  // namespace sonora::model
