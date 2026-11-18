// SPDX-License-Identifier: GPL-3.0-or-later
#include "loop_sources.h"

#include <filesystem>
#include <fstream>
#include <set>
#include <system_error>

namespace sonora::ui {
namespace fs = std::filesystem;

bool DiskLoopFileSystem::list(const std::string& dir, std::vector<loops::FsEntry>& out) const {
    std::error_code ec;
    fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
    if (ec) return false;
    for (const fs::directory_entry& e : it) {
        loops::FsEntry f;
        f.name = e.path().filename().string();
        // A link is not followed: a loop of links must not hang the scan.
        std::error_code se;
        const fs::file_status st = e.symlink_status(se);
        if (se) continue;
        f.is_dir = fs::is_directory(st);
        if (!f.is_dir && !fs::is_regular_file(st)) continue;
        if (!f.is_dir) {
            const auto size = fs::file_size(e.path(), se);
            f.size = se ? 0 : static_cast<std::uint64_t>(size);
            const auto t = fs::last_write_time(e.path(), se);
            f.mtime = se ? 0 : static_cast<std::int64_t>(t.time_since_epoch().count());
        }
        out.push_back(std::move(f));
    }
    return true;
}

bool DiskLoopFileSystem::read(const std::string& path, std::size_t max_bytes,
                              std::string& out) const {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign(max_bytes, '\0');
    in.read(out.data(), static_cast<std::streamsize>(max_bytes));
    out.resize(static_cast<std::size_t>(in.gcount()));
    return true;
}

std::vector<LoopRoot> FolderLoopSource::roots_for(const std::string& named,
                                                  const std::string& session_folder,
                                                  const std::string& home) {
    std::vector<LoopRoot> roots;
    const auto add = [&roots](const std::string& p, bool is_named) {
        if (p.empty()) return;
        for (const LoopRoot& r : roots) {
            if (r.path == p) return;
        }
        roots.push_back({p, is_named});
    };
    add(named, true);
    if (!session_folder.empty()) add((fs::path(session_folder) / "loops").string(), false);
    if (!home.empty()) add((fs::path(home) / "Loops").string(), false);
    return roots;
}

LoopScan FolderLoopSource::scan(const std::vector<LoopRoot>& roots,
                                const loops::ILoopFileSystem& fs) {
    LoopScan result;
    std::set<std::string> seen;
    for (const LoopRoot& root : roots) {
        std::vector<loops::FsEntry> probe;
        if (!fs.list(root.path, probe)) {
            if (root.named) {
                result.problems.push_back("The loop folder \"" + root.path +
                                          "\" is missing or cannot be read.");
            }
            continue;
        }
        loops::LoopScanner scanner(fs, root.path);
        scanner.refresh();
        for (std::size_t i = 0; i < scanner.count(); ++i) {
            loops::LoopEntry e = *scanner.at(i);
            e.path = root.path + "/" + e.path;
            e.id = e.path;
            if (seen.insert(e.id).second) result.entries.push_back(std::move(e));
        }
    }
    return result;
}

}  // namespace sonora::ui
