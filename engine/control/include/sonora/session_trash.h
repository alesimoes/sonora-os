// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session trash of Remove Unused Audio (ADR-0358 §4): unused files are
// renamed into "<session>/Trash/<batch>/<their relative path>", never copied
// and never unlinked, with a manifest.json naming each one (path, size, the
// SHA-256 of its first 64 KiB). Restore renames them back; only a purge
// unlinks. Both folders of every rename are synced.
//
// A batch is a folder named yyyy-mm-dd-hhmm (local time), "-2", "-3"... when
// taken, holding a manifest. A name this object has issued or seen is never
// issued again in its lifetime, so a purge the operator confirmed against
// an older list cannot unlink a newer batch of the same name.
//
// What it moves is confined: a path relative to the session folder, under
// "Audio Files/" or "Rendered/", through no symlink, to a regular file. The
// Trash folder and each batch folder must be real folders, not symlinks.
//
// Partial failure (io_error): what was done stays done, nothing rolls back.
// A batch's manifest lists exactly the files in it, after a failure too.
//
// The control thread's: renames, fsyncs and unlinks on the medium.
#pragma once

#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "sonora/api/unused_media.h"

namespace sonora {

inline constexpr const char* kTrashManifest = "manifest.json";
inline constexpr std::size_t kTrashHeadBytes = std::size_t{64} << 10;

// Whether `name` is a batch name this engine writes: yyyy-mm-dd-hhmm, then
// optionally "-<n>", n from 2. Stricter than api::is_trash_batch_name().
bool is_session_trash_batch(const std::string& name);

class SessionTrash {
public:
    struct Clock {
        std::function<uint64_t()> now_ms;                   // Unix milliseconds
        std::function<std::string(uint64_t ms)> stamp;      // "yyyy-mm-dd-hhmm", local
    };
    // The system clock and local time unless the test gives its own.
    explicit SessionTrash(Clock clock = {});

    // Moves `files` (relative paths) into one new batch. Ok fills `out`;
    // otherwise the refusal (TrashFull, IoError with file, batch, done).
    api::UnusedMediaRefusalInfo move(const std::string& folder,
                                     const std::vector<api::UnusedMediaEntry>& files,
                                     api::UnusedMediaRemoved& out);
    // The batches, oldest first. False with `why` when Trash/ cannot be read.
    bool list(const std::string& folder, api::TrashList& out, std::string& why);
    api::UnusedMediaRefusalInfo restore(const std::string& folder, const std::string& batch);
    api::UnusedMediaRefusalInfo purge(const std::string& folder,
                                      const std::vector<std::string>& batches);

private:
    Clock clock_;
    // "<folder>\n<batch>" of every name issued or listed.
    std::set<std::string> issued_;
    std::string free_name(const std::string& folder, uint64_t now_ms);
};

}  // namespace sonora
