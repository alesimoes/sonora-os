// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loop browser's catalog over real folders (ADR-0163): a disk-backed
// ILoopFileSystem for the scanner, and a source that merges the loops of
// several folders into one list with absolute paths (the engine and the
// importer open files, not "paths relative to some root"). The scan itself is
// a static function with no state, so it runs on a worker thread; the source
// only swaps the finished list in on the interface thread, so the panel never
// reads a list that is being built.
#pragma once

#include <string>
#include <vector>

#include "sonora/loops/loop_scan.h"

namespace sonora::ui {

class DiskLoopFileSystem final : public loops::ILoopFileSystem {
public:
    bool list(const std::string& dir, std::vector<loops::FsEntry>& out) const override;
    bool read(const std::string& path, std::size_t max_bytes, std::string& out) const override;
};

struct LoopRoot {
    std::string path;
    // A folder the operator named: missing or unreadable is a refusal to show.
    // A default one (the session's own loops folder) may simply not exist.
    bool named = false;
};

struct LoopScan {
    std::vector<loops::LoopEntry> entries;
    std::vector<std::string> problems;  // one sentence per named root that could not be read
};

class FolderLoopSource final : public loops::ILoopSource {
public:
    // Any thread; `fs` must outlive the call.
    static LoopScan scan(const std::vector<LoopRoot>& roots, const loops::ILoopFileSystem& fs);

    // The roots the browser reads: the operator's folder (empty: none), the
    // session's "loops" folder and ~/Loops.
    static std::vector<LoopRoot> roots_for(const std::string& named, const std::string& session_folder,
                                           const std::string& home);

    // Interface thread only.
    void set(std::vector<loops::LoopEntry> entries) { entries_ = std::move(entries); }

    std::size_t count() const override { return entries_.size(); }
    const loops::LoopEntry* at(std::size_t i) const override {
        return i < entries_.size() ? &entries_[i] : nullptr;
    }
    std::vector<loops::LoopEntry> search(const loops::LoopQuery& q) const override {
        return loops::filter(entries_, q);
    }

private:
    std::vector<loops::LoopEntry> entries_;
};

}  // namespace sonora::ui
