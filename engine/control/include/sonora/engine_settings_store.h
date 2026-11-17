// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's Preferences values (ADR-0204, protocol 71), kept between runs
// in engine-settings.conf in the user's config folder. Start-up reads the
// file and refuses to start on a value it does not take, naming it; the
// control thread stores a set whole or keeps what it had. Control thread and
// start-up only: files, strings. Nothing here reaches the audio thread.
#pragma once

#include <string>

#include "sonora/api/engine_settings.h"

namespace sonora {

// `config_dir`/engine-settings.conf; empty when `config_dir` is.
std::string engine_settings_file(const std::string& config_dir);

// The values in `path`, every one checked with api::validate(). A missing
// file, or an empty path, gives the defaults: nothing was ever set. False,
// with `why` naming the file, the line or the value, for a file that cannot
// be read, a line that does not parse, or a value out of range; `out` is
// then left as it was. A key this version does not know is skipped, so a
// newer engine's file still starts an older one.
bool load_engine_settings(const std::string& path, api::EngineSettings& out, std::string& why);

// Writes every value by a temporary file and a rename, so a crash leaves the old
// file or the new one. Creates the folder. False, with `why`, when it cannot.
bool save_engine_settings(const std::string& path, const api::EngineSettings& settings,
                          std::string& why);

// The store the control server answers EngineSettingsSet with. `held` is
// what the file gave; `running` what this engine took at start (a flag on
// the command line wins over the file for that run). An empty path keeps the
// values in memory for the run.
class EngineSettingsFile final : public api::EngineSettingsStore {
public:
    EngineSettingsFile(std::string path, api::EngineSettings held, api::EngineSettings running);

    api::EngineSettingsReport set(const api::EngineSettingsSet& request) override;
    api::EngineSettingsReport report() const override;

    // The record folder new sessions go to this run (start-up's choice):
    // empty when the held one was unusable, or `overridden` by --sessions,
    // which a set then lifts only by changing the folder. Reported as
    // kSettingsPendingRecordFolder while it differs from the held one.
    void use_record_folder(std::string in_use, bool overridden);
    // The device a select moved the stream to (ADR-0248): in use now, so a
    // held device equal to it is not pending a restart.
    void use_device(std::string device);

    const api::EngineSettings& held() const { return held_; }
    const api::EngineSettings& running() const { return running_; }

private:
    uint32_t pending() const;

    std::string path_;
    api::EngineSettings held_;
    api::EngineSettings running_;
    bool folder_overridden_ = false;
};

}  // namespace sonora
