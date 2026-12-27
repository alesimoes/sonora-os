// SPDX-License-Identifier: GPL-3.0-or-later
//
// Restore from autosave (ADR-0303) on the control thread, apart from
// engine_control_server.cpp, which is long enough. Nothing here is reached
// from Session::process(): it reads files and hands the saver its jobs.
#include "sonora/session_restore.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>

#include "sonora/api/wire.h"
#include "sonora/engine_control_server.h"
#include "sonora/model/session_file.h"
#include "sonora/platform/file.h"
#include "sonora/session.h"
#include "sonora/session_files/session_folder.h"

namespace sonora {

namespace fs = std::filesystem;

namespace session_restore {

namespace {

constexpr std::uintmax_t kMaxSessionBytes = std::uintmax_t{256} << 20;

uint64_t modified_unix_ms(const fs::path& p) {
    std::error_code ec;
    const fs::file_time_type at = fs::last_write_time(p, ec);
    // C++17 has no clock_cast: the file clock's distance from now, taken
    // from the system clock's now.
    const auto age = ec ? fs::file_time_type::duration::zero() : fs::file_time_type::clock::now() - at;
    const auto when = std::chrono::system_clock::now() -
                      std::chrono::duration_cast<std::chrono::system_clock::duration>(age);
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(when.time_since_epoch()).count();
    return ms > 0 ? static_cast<uint64_t>(ms) : 1;
}

// False when either time cannot be read: the generation then decides alone.
bool written_before(const fs::path& a, const fs::path& b) {
    std::error_code ea, eb;
    const fs::file_time_type at = fs::last_write_time(a, ea);
    const fs::file_time_type bt = fs::last_write_time(b, eb);
    return !ea && !eb && at < bt;
}

}  // namespace

bool read_session_bytes(const std::string& file, std::string& bytes, std::string& why) {
    std::error_code ec;
    const std::uintmax_t size = fs::file_size(file, ec);
    if (ec) {
        why = "cannot read " + file + ": " + ec.message();
        return false;
    }
    if (size > kMaxSessionBytes) {
        why = file + " is larger than any session file";
        return false;
    }
    std::ifstream in(file, std::ios::binary);
    std::ostringstream all;
    all << in.rdbuf();
    if (!in.good() && !in.eof()) {
        why = "cannot read " + file;
        return false;
    }
    bytes = all.str();
    return true;
}

bool newer_autosave(const std::string& session_file, Newer& out) {
    out = Newer{};
    const std::string autosave = session_files::autosave_file_of(session_file);
    std::error_code ec;
    if (fs::equivalent(autosave, session_file, ec)) return false;
    std::string file_bytes, autosave_bytes, why;
    std::uint64_t file_generation = 0, autosave_generation = 0;
    if (!read_session_bytes(session_file, file_bytes, why) ||
        !model::file_save_generation(file_bytes, file_generation)) {
        return false;
    }
    if (!read_session_bytes(autosave, autosave_bytes, why) ||
        !model::file_save_generation(autosave_bytes, autosave_generation) ||
        autosave_generation <= file_generation) {
        return false;
    }
    if (written_before(autosave, session_file)) {
        out.outdated = autosave;
        return false;
    }
    out.autosave = autosave;
    out.bytes = std::move(autosave_bytes);
    out.saved_at_ms = modified_unix_ms(autosave);
    return true;
}

uint64_t next_save_generation(const std::string& session_file) {
    std::uint64_t newest = 0;
    for (const std::string& file : {session_file, session_files::autosave_file_of(session_file)}) {
        std::string bytes, why;
        std::uint64_t generation = 0;
        if (read_session_bytes(file, bytes, why) && model::file_save_generation(bytes, generation)) {
            newest = std::max(newest, generation);
        }
    }
    return newest + 1;
}

bool set_aside_autosave(const std::string& session_file, long long now_seconds, std::string& moved,
                        std::string& why, bool (*sync_directory)(const std::string&)) {
    moved.clear();
    const fs::path autosave = session_files::autosave_file_of(session_file);
    std::error_code ec;
    if (fs::equivalent(autosave, session_file, ec)) return true;
    if (!fs::is_regular_file(fs::symlink_status(autosave, ec))) return true;
    const std::string name = autosave.filename().string();
    const std::string stem = name.substr(0, name.size() - std::string(".sonora").size());
    const std::string stamp = session_files::backup_stamp(now_seconds);
    fs::path to;
    for (unsigned n = 1;; ++n) {
        to = autosave.parent_path() / (stem + "." + stamp + (n > 1 ? "-" + std::to_string(n) : "") + ".sonora");
        std::error_code exists;
        if (!fs::exists(fs::symlink_status(to, exists))) break;
    }
    fs::rename(autosave, to, ec);
    if (ec) {
        why = "the autosave could not be set aside: " + ec.message();
        return false;
    }
    if (sync_directory == nullptr) sync_directory = &platform::sync_directory;
    moved = to.filename().string();
    if (!sync_directory(autosave.parent_path().string())) {
        why = "the autosave was set aside as " + moved + " but its folder would not sync";
        return false;
    }
    return true;
}

}  // namespace session_restore

bool EngineControlServer::discard_as_load(api::ModelRequest& m, std::string& why) {
    if (session_file_.empty()) {
        why = "this session has no saved file to revert to";
        return false;
    }
    if (take_open_or_requested()) {
        why = "stop recording before reverting to the saved file";
        return false;
    }
    std::string bytes;
    if (!session_restore::read_session_bytes(session_file_, bytes, why)) {
        why = "the saved file cannot be opened again: " + why;
        return false;
    }
    m.action = api::ModelAction::Load;
    m.op = api::wire::encode_load(session_file_, bytes);
    discard_pending_ = true;
    return true;
}

bool EngineControlServer::load_restoring(model::Document& next, const std::string& file) {
    session_restore::Newer newer;
    if (!session_restore::newer_autosave(file, newer)) {
        outdated_autosave_ = std::move(newer.outdated);
        return false;
    }
    // One that does not load (a newer format, a MIDI sequence missing) opens
    // the file instead: a restore never leaves the operator with less than
    // the plain open would.
    std::string refused;
    if (!next.load(newer.bytes, session_.config().sample_rate, refused, nullptr, api::wire::kMaxModelBytes)) {
        return false;
    }
    restored_at_ms_ = newer.saved_at_ms;
    adopt_autosave_ = std::move(newer.bytes);
    return true;
}

void EngineControlServer::finish_restoring_load(bool discarding) {
    if (discarding) {
        adopt_autosave_.clear();
        std::string moved, why;
        // Load fenced the saver: no autosave is being written meanwhile.
        if (!session_restore::set_aside_autosave(session_file_, static_cast<long long>(std::time(nullptr)), moved,
                                                 why, opts_.save_sync_directory)) {
            api::EngineEvent e;
            e.kind = api::EventKind::Notice;
            e.text = "Reverted to the saved file, but " + why;
            post_event(e);
        }
    }
    if (!outdated_autosave_.empty()) {
        api::EngineEvent e;
        e.kind = api::EventKind::Notice;
        e.text = "Opened the saved file, not its autosave: the autosave was written before the last "
                 "save. It is kept at " + outdated_autosave_;
        outdated_autosave_.clear();
        post_event(e);
    }
    if (!restoring_) {
        restored_at_ms_ = 0;
        return;
    }
    restoring_ = false;
    // Dirty against the saved file, which only a Save writes; matches no
    // revision, so the next autosave goes to the autosave file again.
    covered_revision_ = std::numeric_limits<uint64_t>::max();
}

void EngineControlServer::final_autosave() {
    if (!opts_.final_autosave || opts_.autosave_period_ms == 0) return;
    // One in flight is queued ahead of this one and holds an older revision.
    autosave_in_flight_ = false;
    autosave_soon_ = true;
    autosave_when_due();
}

}  // namespace sonora
