// SPDX-License-Identifier: GPL-3.0-or-later
//
// Remove unused audio (ADR-0358, protocol 121). The engine, never the
// interface, decides which media files no reader can bring back (§2), so
// the interface shows a preview and acts only through the token it got.
//
//   Command  "session.unused.scan"  no target, no argument.
//            Ok: encode_unused_media_report(). A report whose `refusal` is
//            set lists nothing: the scan was refused (recording, a save or
//            cleanup pending, or a session file that does not parse, named
//            in `refused_file`), which the interface holds as a notice.
//   Command  "session.unused.remove"  argument encode_unused_media_remove():
//            the scan's token and the paths still ticked, a subset of its
//            report. Each moves into a new batch of the session trash
//            (<session>/Trash/<batch>/, same relative path). Ok:
//            encode_trash_list() after the move. Failed: the message is
//            encode_unused_media_refusal() (stale token: rescan; recording;
//            a path the report did not list).
//   Command  "session.trash.list"  no argument. Ok: encode_trash_list().
//   Command  "session.trash.restore"  argument: a batch name. Every file
//            goes back to its path. Ok: the list after. Failed: a refusal
//            (no such batch, a file now at a path, recording).
//   Command  "session.trash.purge"  argument: a batch name, or empty for
//            every batch. Unlinks for good: the one disk-freeing step, behind
//            its own confirmation in the interface (§4). Ok: the list after.
//   Capability "session.unused_media" in Hello::capabilities. Without it the
//            commands are NotImplemented and the interface hides the menu.
//
// Deletion is never a mode of session.unused.remove: only the trash's purge
// unlinks, so a wrong click costs nothing until the trash is emptied.
//
// Every text is line based, "key=value\n", the first line naming its format
// ("unused.report=1") so a key can be added without a protocol bump: a
// decoder skips a key it does not know, and refuses a known single key twice
// or missing, a control byte, or a value past its cap. In an entry line the
// fields are split by tabs and the path comes last. Paths are relative to
// the session folder the SessionFolder event names, '/' separated, never
// absolute and never with a ".." part.
//
// Answered off the audio thread (control thread's worker); all of it
// allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sonora::api {

inline constexpr const char* kCapabilityUnusedMedia = "session.unused_media";
inline constexpr const char* kCommandScanUnusedMedia = "session.unused.scan";
inline constexpr const char* kCommandRemoveUnusedMedia = "session.unused.remove";
inline constexpr const char* kCommandListSessionTrash = "session.trash.list";
inline constexpr const char* kCommandRestoreTrash = "session.trash.restore";
inline constexpr const char* kCommandPurgeTrash = "session.trash.purge";
inline constexpr uint32_t kUnusedMediaFormat = 1;

inline constexpr std::size_t kMaxUnusedEntries = 10000;
inline constexpr std::size_t kMaxUnusedPathBytes = 4096;
inline constexpr std::size_t kMaxTrashBatches = 256;
inline constexpr std::size_t kMaxTrashBatchBytes = 64;
inline constexpr std::size_t kMaxUnusedMediaTextBytes =
    std::size_t{1024} + kMaxUnusedEntries * (kMaxUnusedPathBytes + 64);

enum class UnusedMediaKind : uint32_t { Take = 0, Import = 1, Render = 2, Sidecar = 3 };

enum class UnusedMediaRefusal : uint32_t {
    None = 0,
    StaleToken = 1,         // the model, a take or a listed file changed
    Recording = 2,          // a take records or closes
    Busy = 3,               // a save cleanup or a close is pending
    UnparsableSession = 4,  // a .sonora in the folder does not parse
    NotInReport = 5,        // remove named a path the token's report lacks
    NoSuchBatch = 6,
    RestoreConflict = 7,    // a file already sits at a path to restore
};

struct UnusedMediaEntry {
    std::string path;     // relative to the session folder
    uint64_t bytes = 0;
    UnusedMediaKind kind = UnusedMediaKind::Take;
    uint64_t last_modified_ms = 0;   // Unix milliseconds

    bool operator==(const UnusedMediaEntry& o) const {
        return path == o.path && bytes == o.bytes && kind == o.kind &&
               last_modified_ms == o.last_modified_ms;
    }
};

struct UnusedMediaReport {
    uint64_t token = 0;   // never 0 when not refused
    std::vector<UnusedMediaEntry> entries;   // no path twice
    uint64_t total_bytes = 0;                // the sum of entries' bytes
    UnusedMediaRefusal refusal = UnusedMediaRefusal::None;
    std::string refused_file;   // UnparsableSession: the file, relative

    bool operator==(const UnusedMediaReport& o) const {
        return token == o.token && entries == o.entries && total_bytes == o.total_bytes &&
               refusal == o.refusal && refused_file == o.refused_file;
    }
};

struct UnusedMediaRemove {
    uint64_t token = 0;
    std::vector<std::string> paths;   // at least one, no path twice

    bool operator==(const UnusedMediaRemove& o) const {
        return token == o.token && paths == o.paths;
    }
};

// Why a remove, restore or purge was refused; `file` names the path or
// batch at fault when there is one.
struct UnusedMediaRefusalInfo {
    UnusedMediaRefusal reason = UnusedMediaRefusal::None;
    std::string file;

    bool operator==(const UnusedMediaRefusalInfo& o) const {
        return reason == o.reason && file == o.file;
    }
};

struct TrashBatch {
    std::string name;   // "2026-12-07-1630", [0-9a-z-] only
    uint64_t files = 0;
    uint64_t bytes = 0;

    bool operator==(const TrashBatch& o) const {
        return name == o.name && files == o.files && bytes == o.bytes;
    }
};

struct TrashList {
    std::vector<TrashBatch> batches;   // oldest first, no name twice

    bool operator==(const TrashList& o) const { return batches == o.batches; }
};

const char* unused_media_kind_name(UnusedMediaKind kind);
const char* unused_media_refusal_name(UnusedMediaRefusal reason);
// The words the interface's held notice shows.
std::string unused_media_refusal_words(const UnusedMediaRefusalInfo& info);

bool is_session_relative_path(std::string_view path);
bool is_trash_batch_name(std::string_view name);

// Empty when it may go on the wire; else words naming the first fault.
std::string validate_unused_media_report(const UnusedMediaReport& r);
std::string validate_unused_media_remove(const UnusedMediaRemove& m);
std::string validate_trash_list(const TrashList& l);

// The encoders do not check: validate first.
std::string encode_unused_media_report(const UnusedMediaReport& r);
std::string encode_unused_media_remove(const UnusedMediaRemove& m);
std::string encode_unused_media_refusal(const UnusedMediaRefusalInfo& info);
std::string encode_trash_list(const TrashList& l);

// False with `why` for text this version does not write, as above, and for
// whatever the validators refuse.
bool decode_unused_media_report(std::string_view text, UnusedMediaReport& out, std::string& why);
bool decode_unused_media_remove(std::string_view text, UnusedMediaRemove& out, std::string& why);
bool decode_unused_media_refusal(std::string_view text, UnusedMediaRefusalInfo& out,
                                 std::string& why);
bool decode_trash_list(std::string_view text, TrashList& out, std::string& why);

}  // namespace sonora::api
