// SPDX-License-Identifier: GPL-3.0-or-later
//
// Remove unused audio (ADR-0358, protocol 121). The engine, never the
// interface, decides which media files no reader can bring back (§2), so
// the interface shows a preview and acts only through the token it got.
//
// Every argument and reply fits wire::kMaxText (64 KiB): a report is read in
// pages, a remove names entries by index ranges, and every list has a cap
// whose overflow is counted on the wire, never dropped silently.
//
//   Command  "session.unused.scan"  no target, no argument. Scans, keeps the
//            report under a new token, and answers its first page:
//            Ok: encode_unused_media_page(report, 0). A refused scan
//            (recording, busy, a session file that does not parse, named in
//            `refused_file`) is a page with `refusal` set, no token, no
//            entry; the interface holds it as a notice.
//   Command  "session.unused.page"  argument encode_unused_media_page_request()
//            (token, from). Ok: the page of that report starting at entry
//            `from`. Failed: an encode_unused_media_refusal() text
//            (stale_token; bad_argument for a `from` past the count).
//   Command  "session.unused.remove"  argument encode_unused_media_remove():
//            the token and the ticked entries as index ranges into the
//            report. They move into one new batch of the session trash
//            (<session>/Trash/<batch>/, same relative path), batch named
//            yyyy-mm-dd-hhmm in local time, "-2", "-3"... when taken.
//            Ok: encode_unused_media_removed() (the batch, its files, bytes).
//            Failed: a refusal (stale_token; recording; busy; bad_argument
//            for an index past the count; trash_full at kMaxTrashBatches;
//            io_error, below).
//   Command  "session.trash.list"  no argument. Ok: encode_trash_list().
//   Command  "session.trash.restore"  argument: one batch name, which must
//            pass is_trash_batch_name() or is refused as bad_argument. Every
//            file goes back to its path; the batch is gone. Ok: the list
//            after. Failed: no_such_batch, restore_conflict (a file now sits
//            at a path; nothing moved), recording, busy, io_error.
//   Command  "session.trash.purge"  argument encode_trash_purge(): the
//            batch names the operator confirmed, at least one, each passing
//            is_trash_batch_name(). "Empty trash" names every batch the
//            list showed, so a batch made after the list is never purged.
//            Unlinks for good, the one disk-freeing step (§4). Ok: the list
//            after. Failed: bad_argument, no_such_batch (nothing purged),
//            recording, busy, io_error.
//   Capability "session.unused_media" in Hello::capabilities. Without it the
//            commands are NotImplemented and the interface hides the menu.
//
// Partial failure (io_error): the refusal names the file at fault, the
// batch, and `done`, the files handled before it. What was done stays done
// and nothing is rolled back (a rollback is more renames that can fail the
// same way): a remove's moved files stay in the named batch, whose manifest
// lists exactly them; a restore's restored files are back and the rest stay
// in the batch; a purge's unlinked files are gone and the rest stay. The
// interface shows the refusal held and refreshes the list.
//
// Overflow: at most kMaxUnusedEntries entries; past it the report counts
// the rest in `more` (left on disk; scan again after a remove). A file whose
// name cannot go on the wire (a control byte, over kMaxUnusedPathBytes) is
// never listed and never removed; it counts in `unlisted`, so one odd name
// does not cost the report. The trash holds at most kMaxTrashBatches; the
// next remove is refused trash_full.
//
// Deletion is never a mode of session.unused.remove: only the purge
// unlinks, so a wrong click costs nothing until the trash is emptied.
//
// Texts are line based, "key=value\n", the first line naming the format
// ("unused.page=1") so a key can be added without a protocol bump: a decoder
// skips a key it does not know and refuses a known single key twice or
// missing, a control byte, a value past its cap. In an entry line the
// fields are split by tabs and the path comes last. Paths are relative to
// the session folder the SessionFolder event names, '/' separated, never
// absolute, never with an empty, "." or ".." part.
//
// Answered off the audio thread (control thread's worker); all of it
// allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sonora::api {

inline constexpr const char* kCapabilityUnusedMedia = "session.unused_media";
inline constexpr const char* kCommandScanUnusedMedia = "session.unused.scan";
inline constexpr const char* kCommandUnusedMediaPage = "session.unused.page";
inline constexpr const char* kCommandRemoveUnusedMedia = "session.unused.remove";
inline constexpr const char* kCommandListSessionTrash = "session.trash.list";
inline constexpr const char* kCommandRestoreTrash = "session.trash.restore";
inline constexpr const char* kCommandPurgeTrash = "session.trash.purge";
// The interface's own commands (slice D): the dialog, the trash window and
// the undoable delete of tracks nothing uses (ADR-0358 §5).
inline constexpr const char* kCommandRemoveUnusedAudio = "session.remove_unused_audio";
inline constexpr const char* kCommandSessionTrashWindow = "window.session_trash";
inline constexpr const char* kCommandRemoveUnusedTracks = "edit.remove_unused_tracks";
inline constexpr uint32_t kUnusedMediaFormat = 1;

inline constexpr std::size_t kMaxUnusedEntries = 10000;
inline constexpr std::size_t kMaxUnusedPathBytes = 4096;
inline constexpr std::size_t kMaxTrashBatches = 256;
inline constexpr std::size_t kMaxTrashBatchBytes = 64;
// Every text here, argument or reply, stays within wire::kMaxText.
inline constexpr std::size_t kMaxUnusedMediaTextBytes = std::size_t{64} << 10;

enum class UnusedMediaKind : uint32_t { Take = 0, Import = 1, Render = 2, Sidecar = 3 };

enum class UnusedMediaRefusal : uint32_t {
    None = 0,
    StaleToken = 1,         // the model, a take or a listed file changed
    Recording = 2,          // a take records or closes
    Busy = 3,               // a save cleanup or a close is pending
    UnparsableSession = 4,  // a .sonora in the folder does not parse
    BadArgument = 5,        // an index past the count, a bad batch name
    NoSuchBatch = 6,
    RestoreConflict = 7,    // a file already sits at a path to restore
    TrashFull = 8,          // kMaxTrashBatches batches already
    IoError = 9,            // a rename, fsync or unlink failed; see `done`
};
inline constexpr uint32_t kUnusedMediaRefusalCount = 10;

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

// The whole report, as the engine keeps it and the interface rebuilds it
// from its pages.
struct UnusedMediaReport {
    uint64_t token = 0;   // never 0 when not refused
    std::vector<UnusedMediaEntry> entries;   // at most kMaxUnusedEntries, no path twice
    uint64_t total_bytes = 0;   // the sum of entries' bytes
    uint64_t more = 0;          // unused files past the cap, not listed
    uint64_t unlisted = 0;      // files whose names cannot go on the wire
    UnusedMediaRefusal refusal = UnusedMediaRefusal::None;
    std::string refused_file;   // UnparsableSession: the file, relative

    bool operator==(const UnusedMediaReport& o) const {
        return token == o.token && entries == o.entries && total_bytes == o.total_bytes &&
               more == o.more && unlisted == o.unlisted && refusal == o.refusal &&
               refused_file == o.refused_file;
    }
};

// One page: the report's header and entries [from, from + entries.size()).
struct UnusedMediaPage {
    uint64_t token = 0;
    uint64_t count = 0;   // entries in the whole report
    uint64_t from = 0;
    std::vector<UnusedMediaEntry> entries;
    uint64_t total_bytes = 0;
    uint64_t more = 0;
    uint64_t unlisted = 0;
    UnusedMediaRefusal refusal = UnusedMediaRefusal::None;
    std::string refused_file;
};

struct UnusedMediaPageRequest {
    uint64_t token = 0;
    uint64_t from = 0;
};

// Half-open ranges [first, second) of report indices, ascending, not
// touching or overlapping, none empty.
struct UnusedMediaRemove {
    uint64_t token = 0;
    std::vector<std::pair<uint64_t, uint64_t>> ranges;

    bool operator==(const UnusedMediaRemove& o) const {
        return token == o.token && ranges == o.ranges;
    }
};

struct UnusedMediaRemoved {
    std::string batch;
    uint64_t files = 0;
    uint64_t bytes = 0;

    bool operator==(const UnusedMediaRemoved& o) const {
        return batch == o.batch && files == o.files && bytes == o.bytes;
    }
};

// Why a page, remove, restore or purge was refused. `file`: the path or
// batch at fault; IoError adds the batch it happened in and `done`.
struct UnusedMediaRefusalInfo {
    UnusedMediaRefusal reason = UnusedMediaRefusal::None;
    std::string file;
    std::string batch;
    uint64_t done = 0;

    bool operator==(const UnusedMediaRefusalInfo& o) const {
        return reason == o.reason && file == o.file && batch == o.batch && done == o.done;
    }
};

struct TrashBatch {
    std::string name;   // "2026-12-07-1630", is_trash_batch_name()
    uint64_t created_ms = 0;   // Unix milliseconds, when the remove ran
    uint64_t files = 0;
    uint64_t bytes = 0;

    bool operator==(const TrashBatch& o) const {
        return name == o.name && created_ms == o.created_ms && files == o.files &&
               bytes == o.bytes;
    }
};

struct TrashList {
    std::vector<TrashBatch> batches;   // oldest first, at most kMaxTrashBatches

    bool operator==(const TrashList& o) const { return batches == o.batches; }
};

struct TrashPurge {
    std::vector<std::string> batches;   // at least one, no name twice

    bool operator==(const TrashPurge& o) const { return batches == o.batches; }
};

const char* unused_media_kind_name(UnusedMediaKind kind);
const char* unused_media_refusal_name(UnusedMediaRefusal reason);
bool unused_media_refusal_from_name(std::string_view name, UnusedMediaRefusal& out);
// The words the interface's held notice shows.
std::string unused_media_refusal_words(const UnusedMediaRefusalInfo& info);

bool is_session_relative_path(std::string_view path);
bool is_trash_batch_name(std::string_view name);
// The ranges covering `indices` (ascending, distinct): what a remove sends.
std::vector<std::pair<uint64_t, uint64_t>> unused_media_ranges(
    const std::vector<uint64_t>& indices);

// Empty when it may go on the wire; else words naming the first fault.
std::string validate_unused_media_report(const UnusedMediaReport& r);
std::string validate_unused_media_remove(const UnusedMediaRemove& m);
std::string validate_trash_list(const TrashList& l);
std::string validate_trash_purge(const TrashPurge& p);

// The page of a valid report starting at `from` (<= entries.size()), as
// many entries as keep the text within kMaxUnusedMediaTextBytes; at least
// one when any is left.
std::string encode_unused_media_page(const UnusedMediaReport& r, uint64_t from);
std::string encode_unused_media_page_request(const UnusedMediaPageRequest& q);
std::string encode_unused_media_remove(const UnusedMediaRemove& m);
std::string encode_unused_media_removed(const UnusedMediaRemoved& m);
std::string encode_unused_media_refusal(const UnusedMediaRefusalInfo& info);
std::string encode_trash_list(const TrashList& l);
std::string encode_trash_purge(const TrashPurge& p);

// False with `why` for text this version does not write, as above.
bool decode_unused_media_page(std::string_view text, UnusedMediaPage& out, std::string& why);
bool decode_unused_media_page_request(std::string_view text, UnusedMediaPageRequest& out,
                                      std::string& why);
bool decode_unused_media_remove(std::string_view text, UnusedMediaRemove& out, std::string& why);
bool decode_unused_media_removed(std::string_view text, UnusedMediaRemoved& out,
                                 std::string& why);
bool decode_unused_media_refusal(std::string_view text, UnusedMediaRefusalInfo& out,
                                 std::string& why);
bool decode_trash_list(std::string_view text, TrashList& out, std::string& why);
bool decode_trash_purge(std::string_view text, TrashPurge& out, std::string& why);

// Adds a page to the report being rebuilt: the first (from 0) sets the
// header; each later one must carry the same token and count and start
// where the report ends. False, with `why`, otherwise. The report is whole
// once entries.size() == page.count; the next page starts at entries.size().
bool append_unused_media_page(UnusedMediaReport& report, const UnusedMediaPage& page,
                              std::string& why);

}  // namespace sonora::api
