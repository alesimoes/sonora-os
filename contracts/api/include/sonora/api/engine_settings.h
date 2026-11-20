// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's preferences (ADR-0204, protocol 71; the record folder came in
// 76): one message pair carries them all, so adding the rest of the
// Preferences window costs one bump.
//
// The engine validates a set whole and stores it whole: a value out of range
// refuses the request with a reason the operator sees, and nothing is
// clamped, because a clamped value is one the operator did not ask for and
// would not know about. None of it is ever applied on the audio thread
// (ADR-0204 section 4).
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace sonora::api {

// Ranges, each the engine's own command-line flag's (engine/app --help), so a
// value the Preferences window accepts is one a start-up flag accepts too.
inline constexpr uint32_t kMaxAutosaveIntervalS = 86400;   // 0: autosave off
inline constexpr uint32_t kMaxBackupCount = 1000;          // 0: no backups
inline constexpr uint32_t kMaxAutosaveKeep = 100;          // 0: no rotated autosaves
inline constexpr uint32_t kMinAutomatchMs = 10;            // SessionConfig::kMinTouchReturnMs
inline constexpr uint32_t kMaxAutomatchMs = 5000;          // SessionConfig::kMaxTouchReturnMs
inline constexpr uint32_t kMinBufferFrames = 16;           // 0: the backend's default
inline constexpr uint32_t kMaxBufferFrames = 8192;
// A PipeWire node name or an ALSA "hw:CARD=...,DEV=..." id; no real one comes
// near it.
inline constexpr std::size_t kMaxDeviceIdBytes = 256;
// Linux's PATH_MAX: a longer folder could not be opened anyway.
inline constexpr std::size_t kMaxRecordFolderBytes = 4096;

struct EngineSettings {
    uint32_t autosave_interval_s = 60;
    uint32_t backup_count = 20;   // session_files' kDefaultBackups
    uint32_t automatch_ms = 250;  // SessionConfig::touch_return_ms
    std::string device_id;        // empty: the system's default device
    uint32_t buffer_frames = 0;   // 0: the backend's default period
    // Protocol 76 (ADR-0204 amendment of 2026-11-15): the absolute folder a
    // new session's own folder is made in, so its takes are recorded there.
    // An open session keeps the folder it has, and no take is ever moved.
    // Empty: the engine's sessions folder, as before 76.
    std::string record_folder;
    // Protocol 105 (ADR-0303): rotated autosave copies kept in "Session File
    // Backups/" besides the plain newest one; 0 keeps only the plain one.
    uint32_t autosave_keep = 5;

    bool operator==(const EngineSettings& o) const {
        return autosave_interval_s == o.autosave_interval_s && backup_count == o.backup_count &&
               automatch_ms == o.automatch_ms && device_id == o.device_id &&
               buffer_frames == o.buffer_frames && record_folder == o.record_folder &&
               autosave_keep == o.autosave_keep;
    }
    bool operator!=(const EngineSettings& o) const { return !(*this == o); }
};

// Which value refused a set. The first one found, in declaration order; the
// wire carries the number, so a value keeps its number for good.
enum class SettingsRefusal : uint32_t {
    None = 0,
    AutosaveInterval = 1,
    BackupCount = 2,
    AutomatchTime = 3,
    DeviceId = 4,
    BufferFrames = 5,
    // Valid, but the engine could not keep them (its preferences file could
    // not be written); nothing changed.
    NotStored = 6,
    // Protocol 76: not an absolute folder, or (the engine's own check, on its
    // control thread) one it cannot make or write in.
    RecordFolder = 7,
    // Protocol 105: the autosave copies kept are outside 0 to kMaxAutosaveKeep.
    AutosaveKeep = 8,
};
inline constexpr uint32_t kLastSettingsRefusal =
    static_cast<uint32_t>(SettingsRefusal::AutosaveKeep);

// "/..." on Linux; "C:\...", "C:/..." or "\\server\..." for the
// Windows port (ADR-0008). Checked by text so this header needs no
// <filesystem>: everything that includes messages.h includes it.
inline bool is_absolute_folder(const std::string& path) {
    if (path.empty()) return false;
    if (path[0] == '/') return true;
    if (path.size() >= 2 && path[0] == '\\' && path[1] == '\\') return true;
    const char d = path[0];
    return path.size() >= 3 && ((d >= 'A' && d <= 'Z') || (d >= 'a' && d <= 'z')) &&
           path[1] == ':' && (path[2] == '\\' || path[2] == '/');
}

// The words for a text value holding a control byte, or empty.
inline std::string control_byte_in(const std::string& text, const char* what) {
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7F) {
            return std::string(what) + " holds control byte " + std::to_string(u);
        }
    }
    return {};
}

// EngineSettingsReport::pending: stored values the running engine does not
// use yet. AutoMatch is a session's construction-time setting, so it waits
// for the next session open; the device and the buffer wait for the next
// engine start (ADR-0204 section 4).
inline constexpr uint32_t kSettingsPendingSessionOpen = 1u << 0;
inline constexpr uint32_t kSettingsPendingRestart = 1u << 1;
// Protocol 76: the record folder held is not the one new sessions go to.
// The engine started with it unusable (a drive not plugged in), or a
// --sessions flag overrides it for the run: new sessions go to the sessions
// folder, and the window must not say they go to the record folder. A set
// that keeps the folder checks it again and takes it once it can be used
// (unless --sessions holds); a set that changes it takes it at once.
inline constexpr uint32_t kSettingsPendingRecordFolder = 1u << 2;
inline constexpr uint32_t kSettingsPendingFlags =
    kSettingsPendingSessionOpen | kSettingsPendingRestart | kSettingsPendingRecordFolder;

// None, with `reason` cleared, when every value is in range; otherwise the
// first value out of range and words naming it, its value and its range.
inline SettingsRefusal validate(const EngineSettings& s, std::string& reason) {
    reason.clear();
    if (s.autosave_interval_s > kMaxAutosaveIntervalS) {
        reason = "autosave interval " + std::to_string(s.autosave_interval_s) +
                 " s is outside 0 (off) to " + std::to_string(kMaxAutosaveIntervalS) + " s";
        return SettingsRefusal::AutosaveInterval;
    }
    if (s.backup_count > kMaxBackupCount) {
        reason = "backup count " + std::to_string(s.backup_count) + " is outside 0 (none) to " +
                 std::to_string(kMaxBackupCount);
        return SettingsRefusal::BackupCount;
    }
    if (s.automatch_ms < kMinAutomatchMs || s.automatch_ms > kMaxAutomatchMs) {
        reason = "AutoMatch time " + std::to_string(s.automatch_ms) + " ms is outside " +
                 std::to_string(kMinAutomatchMs) + " to " + std::to_string(kMaxAutomatchMs) +
                 " ms";
        return SettingsRefusal::AutomatchTime;
    }
    if (s.device_id.size() > kMaxDeviceIdBytes) {
        reason = "audio device id of " + std::to_string(s.device_id.size()) +
                 " bytes is over the cap of " + std::to_string(kMaxDeviceIdBytes);
        return SettingsRefusal::DeviceId;
    }
    reason = control_byte_in(s.device_id, "audio device id");
    if (!reason.empty()) return SettingsRefusal::DeviceId;
    if (s.buffer_frames != 0 &&
        (s.buffer_frames < kMinBufferFrames || s.buffer_frames > kMaxBufferFrames)) {
        reason = "buffer of " + std::to_string(s.buffer_frames) +
                 " frames is outside 0 (backend default) or " + std::to_string(kMinBufferFrames) +
                 " to " + std::to_string(kMaxBufferFrames);
        return SettingsRefusal::BufferFrames;
    }
    if (!s.record_folder.empty()) {
        if (s.record_folder.size() > kMaxRecordFolderBytes) {
            reason = "record folder of " + std::to_string(s.record_folder.size()) +
                     " bytes is over the cap of " + std::to_string(kMaxRecordFolderBytes);
            return SettingsRefusal::RecordFolder;
        }
        reason = control_byte_in(s.record_folder, "record folder");
        if (!reason.empty()) return SettingsRefusal::RecordFolder;
        if (!is_absolute_folder(s.record_folder)) {
            reason = "record folder \"" + s.record_folder +
                     "\" is not an absolute folder; give its whole path";
            return SettingsRefusal::RecordFolder;
        }
    }
    if (s.autosave_keep > kMaxAutosaveKeep) {
        reason = "autosave copies kept " + std::to_string(s.autosave_keep) +
                 " is outside 0 (none) to " + std::to_string(kMaxAutosaveKeep);
        return SettingsRefusal::AutosaveKeep;
    }
    return SettingsRefusal::None;
}

// --- client -> engine (wire type 11) ----------------------------------------

// Every value; the window sends what it shows, unchanged ones included,
// so a set never depends on what the engine held before. `seq` is assigned
// by EngineControl::send_settings(), like every request's.
struct EngineSettingsSet {
    uint64_t seq = 0;
    EngineSettings settings;
};

// --- engine -> client (wire type 12) ----------------------------------------

// The answer to a set (its `seq`), and, with seq 0, what the engine holds,
// sent after Hello and whenever its settings change from elsewhere.
struct EngineSettingsReport {
    uint64_t seq = 0;
    // What the engine holds after the request: the request's values when it
    // was taken, the unchanged ones when it was refused.
    EngineSettings settings;
    SettingsRefusal refusal = SettingsRefusal::None;
    // Empty exactly when refusal is None; the decoder refuses either half
    // without the other, so a refusal always reaches the operator in words.
    std::string reason;
    uint32_t pending = 0;   // kSettingsPending* flags
};

// Where the engine keeps them, on its control thread. The engine implements
// it; interface and engine tests inject FakeEngineSettings
// (contracts/api/testing).
class EngineSettingsStore {
public:
    virtual ~EngineSettingsStore() = default;
    // Validates `request` whole and stores it whole, or refuses it and keeps
    // what it had. The report's seq is the request's.
    virtual EngineSettingsReport set(const EngineSettingsSet& request) = 0;
    // What is held now, seq 0.
    virtual EngineSettingsReport report() const = 0;
};

}  // namespace sonora::api
