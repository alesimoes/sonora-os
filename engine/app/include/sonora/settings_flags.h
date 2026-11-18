// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Preferences file (ADR-0204) against the command line: a flag given for
// a run wins over the file for that run, and the file is left as it is.
// Start-up only.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "sonora/api/engine_settings.h"

namespace sonora {

// Which of the five a flag set (--autosave-seconds, --backups,
// --automatch-ms, --device, --alsa-period).
struct GivenFlags {
    bool autosave = false;
    bool backups = false;
    bool automatch = false;
    bool device = false;
    bool alsa_period = false;
};

// The values the engine is started with, as the flags left them.
struct RunSettings {
    uint64_t autosave_period_ms = 0;
    std::size_t backups = 0;
    uint32_t automatch_ms = 0;
    std::string device;
    // ALSA's period; a JACK or PipeWire server's is the server's own.
    uint32_t alsa_period_frames = 0;
};

// Fills each value of `run` no flag set from `stored` (a buffer of 0 keeps
// the backend's default, an empty device the usual choice), and returns what
// this run uses, for EngineSettingsReport::pending.
api::EngineSettings take_settings(const api::EngineSettings& stored, const GivenFlags& given,
                                  RunSettings& run);

}  // namespace sonora
