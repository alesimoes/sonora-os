// SPDX-License-Identifier: GPL-3.0-or-later
//
// Installing an update and when it may be done (ADR-0344 section 5). Never
// without the user's click; never while recording, playing or with unsaved
// changes; and closed (refused) when that cannot be told.
//
// Neutral (ADR-0008). Never on the audio thread.
#pragma once

#include <cstdint>
#include <string>

namespace sonora::update {

enum class Activity : uint32_t {
    Idle = 0,
    Recording = 1,
    Playing = 2,
    UnsavedChanges = 3,
    Unknown = 4,   // the state could not be read: treated as busy
};

// Fed by the interface's transport and session state.
class ActivityGate {
public:
    virtual ~ActivityGate() = default;
    virtual Activity activity() const = 0;
};

inline bool may_install(Activity a) { return a == Activity::Idle; }

enum class ApplyStatus : uint32_t {
    Started = 0,     // the installer runs; the app leaves to be restarted
    Refused = 1,     // the gate, a failed check, or the user said no
    Failed = 2,      // the installer failed; the running version is intact
    Unsupported = 3, // this channel installs elsewhere (image: sonora-update)
};

struct ApplyResult {
    ApplyStatus status = ApplyStatus::Refused;
    std::string reason;   // words the operator sees for all but Started
};

// One per channel (SONORA_CHANNEL): the .deb helper through pkexec, the
// Windows installer, the image's sonora-update; dev and tgz are
// Unsupported. The applier checks the package again itself: the
// interface is never the only barrier.
class UpdateApplier {
public:
    virtual ~UpdateApplier() = default;
    // `package` is a file whose size and SHA-256 matched the manifest;
    // `manifest` and `signature` are the bytes that said so.
    virtual ApplyResult apply(const std::string& package, const std::string& manifest,
                              const std::string& signature) = 0;
};

}  // namespace sonora::update
