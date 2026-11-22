// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a verified manifest means for the running install (ADR-0344
// section 2): offer only a higher version, never a downgrade; the running
// version listed as revoked is a strong warning; past `expires` the offer
// is shown as unconfirmed and nothing may install; the package is the one
// for this channel's kind and architecture.
//
// Neutral (ADR-0008). Never on the audio thread.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "sonora/update/manifest.h"

namespace sonora::update {

struct Evaluation {
    bool newer = false;        // latest.version above the running one
    bool revoked = false;      // the running version is in `revoked`
    bool expired = false;      // today is past `expires`: install refused
    bool below_minimum = false;   // older than latest.min_supported
    std::optional<Artifact> artifact;   // this install's package, if listed
};

// `today_days`: days since 1970-01-01 from the injected Clock. `kind` and
// `arch` select the artifact ("deb", "amd64"); an empty kind selects none.
// A running version that does not parse (a dev tree) is compared as 0.0.0.
Evaluation evaluate(const Manifest& m, const std::string& running_version, int64_t today_days,
                    const std::string& kind, const std::string& arch);

}  // namespace sonora::update
