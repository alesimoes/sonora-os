// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/settings_flags.h"

namespace sonora {

api::EngineSettings take_settings(const api::EngineSettings& stored, const GivenFlags& given,
                                  RunSettings& run) {
    api::EngineSettings running = stored;
    if (given.autosave) {
        running.autosave_interval_s = static_cast<uint32_t>(run.autosave_period_ms / 1000);
    } else {
        run.autosave_period_ms = uint64_t{stored.autosave_interval_s} * 1000;
    }
    if (given.backups) {
        running.backup_count = static_cast<uint32_t>(run.backups);
    } else {
        run.backups = stored.backup_count;
    }
    if (given.automatch) {
        running.automatch_ms = run.automatch_ms;
    } else {
        run.automatch_ms = stored.automatch_ms;
    }
    if (given.device) {
        running.device_id = run.device;
    } else {
        run.device = stored.device_id;
    }
    // Whether a JACK or PipeWire server needs a graph restart to change its
    // period is unmeasured (ADR-0204); only ALSA takes it from the engine.
    if (given.alsa_period) {
        running.buffer_frames = run.alsa_period_frames;
    } else if (stored.buffer_frames != 0) {
        run.alsa_period_frames = stored.buffer_frames;
    }
    return running;
}

}  // namespace sonora
