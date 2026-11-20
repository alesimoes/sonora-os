// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/autosave_rotation.h"

#include <ctime>
#include <filesystem>
#include <functional>

#include "sonora/platform/file.h"
#include "sonora/session_restore.h"

namespace sonora {

namespace fs = std::filesystem;

namespace {

long long now_seconds() { return static_cast<long long>(std::time(nullptr)); }

}  // namespace

AutosaveRotation::AutosaveRotation(session_files::SessionFolder::SyncDirectory sync_directory, Clock clock)
    : sync_directory_(sync_directory != nullptr ? sync_directory : &platform::sync_directory),
      clock_(clock != nullptr ? clock : &now_seconds) {}

bool AutosaveRotation::write_copy(const std::string& bytes, const std::string& to, std::string& why) {
    const std::string tmp = to + ".tmp";
    std::error_code ec;
    fs::remove(tmp, ec);
    std::FILE* out = platform::create_exclusive(tmp);
    if (out == nullptr) {
        why = "cannot write " + tmp;
        return false;
    }
    bool ok = bytes.empty() || std::fwrite(bytes.data(), 1, bytes.size(), out) == bytes.size();
    ok = ok && platform::sync_data(out);
    ok = std::fclose(out) == 0 && ok;
    if (ok) fs::rename(tmp, to, ec);
    if (!ok || ec) {
        fs::remove(tmp, ec);
        why = "cannot write the autosave copy " + to;
        return false;
    }
    if (!sync_directory_(fs::path(to).parent_path().string())) {
        why = "the autosave copy " + to + " is written but its folder would not sync";
        return false;
    }
    return true;
}

bool AutosaveRotation::after_autosave(session_files::SessionFolder& folder, const std::string& autosave_file,
                                      bool take_open, std::string& caution) {
    caution.clear();
    if (take_open || keep_ == 0) return true;
    std::string bytes, why;
    if (!session_restore::read_session_bytes(autosave_file, bytes, why)) {
        caution = "no autosave copy was kept: " + why;
        return false;
    }
    const long long now = clock_();
    const std::size_t hash = std::hash<std::string>{}(bytes);
    const auto last = last_.find(autosave_file);
    if (last != last_.end() &&
        (last->second.hash == hash || now - last->second.at < kMinSecondsBetweenCopies)) {
        return true;
    }
    const fs::path plain(autosave_file);
    const std::string name = plain.filename().string();
    // "<stem>.autosave", so rotated_backup_name() and prune_backups() treat
    // the copies as one series apart from the Save backups of "<stem>".
    const std::string stem = name.substr(0, name.size() - std::string(".sonora").size());
    const std::string stamp = session_files::backup_stamp(now);
    fs::path to;
    for (unsigned n = 1;; ++n) {
        to = plain.parent_path() / (stem + "." + stamp + (n > 1 ? "-" + std::to_string(n) : "") + ".sonora");
        std::error_code ec;
        if (!fs::exists(fs::symlink_status(to, ec))) break;
    }
    if (!write_copy(bytes, to.string(), why)) {
        caution = why;
        return false;
    }
    ++copies_written_;
    last_[autosave_file] = Last{now, hash};
    std::string pruned;
    folder.prune_backups(session_files::session_folder_of(autosave_file), stem, keep_, pruned);
    caution = pruned;
    return pruned.empty();
}

}  // namespace sonora
