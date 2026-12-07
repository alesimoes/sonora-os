// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/session_files/session_writers.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <random>
#include <system_error>
#include <vector>

#include "sonora/platform/file.h"

namespace sonora::session_files {

namespace fs = std::filesystem;
using platform::FolderLock;

namespace {

// Each try names a fresh folder; a name taken by another writer, or a folder
// the engine removed as a dead writer's before this one locked it, costs a
// try. Two writers looking for the gate at the same instant also cost one.
constexpr int kTries = 4;

std::string writers_dir(const std::string& session_folder) {
    return (fs::path(session_folder) / kSessionWritersDir).string();
}

std::string fresh_name() {
    static std::atomic<std::uint64_t> counter{0};
    static const std::uint64_t salt = [] {
        std::random_device rd;
        return (static_cast<std::uint64_t>(rd()) << 32) ^ rd();
    }();
    return std::to_string(salt) + "-" + std::to_string(counter.fetch_add(1));
}

// Whether the engine holds the gate. Taken and dropped at once: a writer
// never keeps it.
bool gate_busy(const std::string& dir) {
    FolderLock probe;
    std::string why;
    return probe.acquire(dir, why) != FolderLock::Result::Held;
}

}  // namespace

SessionWriterMark::SessionWriterMark() = default;

SessionWriterMark::~SessionWriterMark() { end(); }

bool SessionWriterMark::held() const { return lock_ != nullptr; }

bool SessionWriterMark::begin(const std::string& session_folder, std::string& why) {
    if (held()) return true;
    const std::string root = writers_dir(session_folder);
    std::error_code ec;
    fs::create_directories(root, ec);
    if (ec) {
        why = "cannot create " + root + ": " + ec.message();
        return false;
    }
    bool engine_busy = false;
    for (int i = 0; i < kTries; ++i) {
        const std::string dir = (fs::path(root) / fresh_name()).string();
        if (!fs::create_directory(dir, ec) || ec) continue;
        auto lock = std::make_unique<FolderLock>();
        std::string lock_why;
        if (lock->acquire(dir, lock_why) != FolderLock::Result::Held) {
            fs::remove(dir, ec);
            continue;
        }
        // Published; now look for the engine.
        if (!gate_busy(root) && fs::is_directory(dir, ec)) {
            lock_ = std::move(lock);
            dir_ = dir;
            return true;
        }
        engine_busy = true;
        lock.reset();
        fs::remove(dir, ec);
    }
    why = engine_busy ? "Remove Unused Audio is working on this session; try again when it is done"
                      : "cannot mark " + root + " as being written";
    return false;
}

void SessionWriterMark::end() {
    if (!lock_) return;
    lock_.reset();
    std::error_code ec;
    fs::remove(dir_, ec);
    dir_.clear();
}

SessionWritersGate::SessionWritersGate() = default;

SessionWritersGate::~SessionWritersGate() = default;

bool SessionWritersGate::acquire(const std::string& session_folder) {
    lock_.reset();
    const std::string root = writers_dir(session_folder);
    std::error_code ec;
    fs::create_directories(root, ec);
    if (ec) return false;
    auto gate = std::make_unique<FolderLock>();
    std::string why;
    if (gate->acquire(root, why) != FolderLock::Result::Held) return false;
    std::vector<fs::path> gone;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type;
        if (!it->is_directory(type) || it->is_symlink(type)) continue;
        FolderLock probe;
        const FolderLock::Result r = probe.acquire(it->path().string(), why);
        if (r == FolderLock::Result::Busy) return false;
        if (r == FolderLock::Result::Held) gone.push_back(it->path());
    }
    if (ec) return false;
    // Empty folders only: a writer's folder holds nothing, so anything else
    // in one is not ours to delete.
    for (const fs::path& p : gone) fs::remove(p, ec);
    lock_ = std::move(gate);
    return true;
}

}  // namespace sonora::session_files
