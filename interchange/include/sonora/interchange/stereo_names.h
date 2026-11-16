// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Pro Tools stereo tracks reach us as two mono tracks whose names differ by a
// left/right marker, in whatever form the engineer typed it. One rule for the
// AAF and the .ptx import so both fold the same pairs.

#include <string>

namespace sonora::interchange {

// True when `left` and `right` read as the two sides of one track: equal
// names, or the same stem once a side marker is taken off each ("X.L"/"X.R",
// "X L"/"X R", "XL"/"XR", "Guit RIF L"/"Guit Rif R"; the stems may differ by
// one character, as "Teclado distL.L"/"Teclado Disto R.R" do). `stem` is the
// track's name without the marker. The caller still checks the clips line up:
// a name alone never folds two tracks.
bool stereo_names_pair(const std::string& left, const std::string& right, std::string& stem);

}  // namespace sonora::interchange
