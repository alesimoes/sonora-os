// SPDX-License-Identifier: GPL-3.0-or-later
//
// One reference song of AS Loudness' Reference view (ADR-0419): what was
// measured from its file, which is all the view needs afterwards. The stored
// curve stays usable when the file, or the stick it was on, is gone.
#pragma once

#include <string>

#include "sonora/spectral_match/band_curve.h"

namespace sonora::ui {

struct ReferenceEntry {
    enum class Status {
        Analysing,   // no curve yet
        Ok,
        Missing,     // the curve is the stored one; the file is not there now
        Refused,     // no curve: `error` says why
    };

    int id = 0;            // the library's, for matching a finished analysis
    std::string path;      // UTF-8, verbatim
    std::string name;      // the file name, never parsed
    bool enabled = true;
    Status status = Status::Analysing;
    std::string error;
    double sample_rate = 0.0;
    double length_s = 0.0;
    spectral_match::Curve db{};

    bool has_curve() const { return status == Status::Ok || status == Status::Missing; }
};

}  // namespace sonora::ui
