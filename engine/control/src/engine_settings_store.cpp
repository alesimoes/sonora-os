// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/engine_settings_store.h"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <system_error>
#include <utility>

#include "sonora/platform/file.h"
#include "sonora/platform/process.h"
#include "sonora/record_folder.h"

namespace sonora {

namespace fs = std::filesystem;

namespace {

// Five short lines and a comment; anything near this is not ours.
constexpr std::uintmax_t kMaxFileBytes = 64 * 1024;

constexpr const char* kAutosave = "autosave_interval_s";
constexpr const char* kBackups = "backup_count";
constexpr const char* kAutomatch = "automatch_ms";
constexpr const char* kDevice = "device";
constexpr const char* kBuffer = "buffer_frames";
constexpr const char* kRecordFolder = "record_folder";
constexpr const char* kAutosaveKeep = "autosave_keep";

// Digits only: a sign, a space or a suffix is a typo the operator should
// hear about, not a number strtoul would half-read.
bool parse_u32(const std::string& text, uint32_t& out) {
    if (text.empty() || text.size() > 10) return false;
    uint64_t v = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<uint64_t>(c - '0');
    }
    if (v > UINT32_MAX) return false;
    out = static_cast<uint32_t>(v);
    return true;
}

bool read_text(const std::string& path, std::string& text, bool& missing, std::string& why) {
    std::error_code ec;
    missing = false;
    if (!fs::exists(path, ec)) {
        if (ec) {
            why = "cannot read " + path + ": " + ec.message();
            return false;
        }
        missing = true;
        return true;
    }
    const std::uintmax_t size = fs::file_size(path, ec);
    if (ec) {
        why = "cannot read " + path + ": " + ec.message();
        return false;
    }
    if (size > kMaxFileBytes) {
        why = path + " is " + std::to_string(size) + " bytes, over the " +
              std::to_string(kMaxFileBytes) + " an engine settings file can be";
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        why = "cannot read " + path + ": " + std::strerror(errno);
        return false;
    }
    std::ostringstream all;
    all << in.rdbuf();
    text = all.str();
    return true;
}

// One `key=value` line into `s`. The device and the record folder take the
// rest of the line as it is, spaces included: a PipeWire node name and a
// folder may hold them.
bool parse_line(const std::string& line, api::EngineSettings& s, std::string& why) {
    const std::size_t eq = line.find('=');
    if (eq == std::string::npos) {
        why = "\"" + line + "\" is not key=value";
        return false;
    }
    const std::string key = line.substr(0, eq);
    const std::string value = line.substr(eq + 1);
    if (key == kDevice) {
        s.device_id = value;
        return true;
    }
    if (key == kRecordFolder) {
        s.record_folder = value;
        return true;
    }
    uint32_t* field = key == kAutosave    ? &s.autosave_interval_s
                      : key == kBackups   ? &s.backup_count
                      : key == kAutomatch ? &s.automatch_ms
                      : key == kBuffer    ? &s.buffer_frames
                      : key == kAutosaveKeep ? &s.autosave_keep
                                          : nullptr;
    if (field == nullptr) return true;
    if (!parse_u32(value, *field)) {
        why = key + " is \"" + value + "\", not a whole number";
        return false;
    }
    return true;
}

}  // namespace

std::string engine_settings_file(const std::string& config_dir) {
    if (config_dir.empty()) return {};
    return (fs::path(config_dir) / "engine-settings.conf").string();
}

bool load_engine_settings(const std::string& path, api::EngineSettings& out, std::string& why) {
    if (path.empty()) return true;
    std::string text;
    bool missing = false;
    if (!read_text(path, text, missing, why)) return false;
    if (missing) return true;

    api::EngineSettings s = out;
    std::istringstream lines(text);
    std::string line;
    for (int number = 1; std::getline(lines, line); ++number) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        std::string bad;
        if (!parse_line(line, s, bad)) {
            why = path + ", line " + std::to_string(number) + ": " + bad;
            return false;
        }
    }
    std::string reason;
    if (api::validate(s, reason) != api::SettingsRefusal::None) {
        why = path + ": " + reason;
        return false;
    }
    out = std::move(s);
    return true;
}

bool save_engine_settings(const std::string& path, const api::EngineSettings& settings,
                          std::string& why) {
    std::ostringstream text;
    text << "# SonoraOS engine settings (ADR-0204), written by the Preferences window.\n"
            "# A value out of range stops the engine at start, naming it.\n"
         << kAutosave << '=' << settings.autosave_interval_s << '\n'
         << kBackups << '=' << settings.backup_count << '\n'
         << kAutomatch << '=' << settings.automatch_ms << '\n'
         << kDevice << '=' << settings.device_id << '\n'
         << kBuffer << '=' << settings.buffer_frames << '\n'
         << kRecordFolder << '=' << settings.record_folder << '\n'
         << kAutosaveKeep << '=' << settings.autosave_keep << '\n';
    const std::string bytes = text.str();

    const fs::path target(path);
    const fs::path dir = target.has_parent_path() ? target.parent_path() : fs::path(".");
    std::error_code ec;
    fs::create_directories(dir, ec);
    const std::string tmp = (dir / (target.filename().string() + ".tmp-" +
                                    std::to_string(platform::current_process_id()) + "-" +
                                    std::to_string(std::random_device{}())))
                                .string();
    std::FILE* f = platform::create_exclusive(tmp);
    if (!f) {
        why = "cannot write " + tmp + ": " + std::strerror(errno);
        return false;
    }
    const bool written = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    const bool synced = written && platform::sync_data(f);
    const bool closed = std::fclose(f) == 0;
    if (!written || !synced || !closed) {
        why = "cannot write " + tmp + ": " + std::strerror(errno);
        fs::remove(tmp, ec);
        return false;
    }
    fs::rename(tmp, target, ec);
    if (ec) {
        why = "cannot replace " + path + ": " + ec.message();
        fs::remove(tmp, ec);
        return false;
    }
    // Written and renamed: a lost folder sync costs a setting, not a take.
    platform::sync_directory(dir.string());
    return true;
}

EngineSettingsFile::EngineSettingsFile(std::string path, api::EngineSettings held,
                                       api::EngineSettings running)
    : path_(std::move(path)), held_(std::move(held)), running_(std::move(running)) {}

api::EngineSettingsReport EngineSettingsFile::set(const api::EngineSettingsSet& request) {
    api::EngineSettingsReport r;
    r.seq = request.seq;
    r.refusal = api::validate(request.settings, r.reason);
    // Only a new folder is checked: one already held was checked when it was
    // set, and a drive unplugged since must not refuse a change of autosave.
    // A session made in it while it is gone is refused at the Load instead.
    if (r.refusal == api::SettingsRefusal::None && !request.settings.record_folder.empty() &&
        request.settings.record_folder != held_.record_folder &&
        !check_record_folder(request.settings.record_folder, r.reason)) {
        r.refusal = api::SettingsRefusal::RecordFolder;
    }
    if (r.refusal == api::SettingsRefusal::None && !path_.empty()) {
        std::string why;
        if (!save_engine_settings(path_, request.settings, why)) {
            r.refusal = api::SettingsRefusal::NotStored;
            r.reason = "the engine's preferences were not changed: " + why;
        }
    }
    if (r.refusal == api::SettingsRefusal::None) {
        const bool folder_changed = request.settings.record_folder != held_.record_folder;
        held_ = request.settings;
        // The control server applies these at once (ADR-0204 section 4; the
        // record folder at the next new session, which is "at once" too).
        running_.autosave_interval_s = held_.autosave_interval_s;
        running_.backup_count = held_.backup_count;
        running_.autosave_keep = held_.autosave_keep;
        if (folder_changed) {
            running_.record_folder = held_.record_folder;
        } else if (held_.record_folder != running_.record_folder && !folder_overridden_) {
            // Unusable since start-up: taken once it can be used (the drive
            // plugged in since), and otherwise still said as pending.
            std::string why;
            if (check_record_folder(held_.record_folder, why)) {
                running_.record_folder = held_.record_folder;
            }
        }
    }
    r.settings = held_;
    r.pending = pending();
    return r;
}

api::EngineSettingsReport EngineSettingsFile::report() const {
    api::EngineSettingsReport r;
    r.settings = held_;
    r.pending = pending();
    return r;
}

uint32_t EngineSettingsFile::pending() const {
    // AutoMatch is fixed when the Session is built, and the Session lives as
    // long as the engine: a session opened later keeps it. So it waits for a
    // restart, like the device and the buffer, never for a session open.
    uint32_t p = 0;
    if (held_.automatch_ms != running_.automatch_ms || held_.device_id != running_.device_id ||
        held_.buffer_frames != running_.buffer_frames) {
        p |= api::kSettingsPendingRestart;
    }
    if (held_.record_folder != running_.record_folder) p |= api::kSettingsPendingRecordFolder;
    return p;
}

void EngineSettingsFile::use_record_folder(std::string in_use, bool overridden) {
    running_.record_folder = std::move(in_use);
    folder_overridden_ = overridden;
}

void EngineSettingsFile::use_device(std::string device) { running_.device_id = std::move(device); }

}  // namespace sonora
