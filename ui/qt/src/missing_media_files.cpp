// SPDX-License-Identifier: GPL-3.0-or-later
#include "missing_media_files.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <system_error>

namespace sonora::ui {

namespace fs = std::filesystem;

namespace {

bool inside(const fs::path& folder, const fs::path& file, fs::path& rel) {
    rel = file.lexically_relative(folder);
    return !rel.empty() && *rel.begin() != "..";
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// "name.wav", then "name 2.wav", ... the first that is free.
fs::path free_name(const fs::path& dir, const fs::path& name) {
    fs::path p = dir / name;
    std::error_code ec;
    for (int n = 2; fs::exists(p, ec); ++n) {
        p = dir / (name.stem().string() + " " + std::to_string(n) + name.extension().string());
    }
    return p;
}

}  // namespace

bool relink_path_for(const std::string& folder, const std::string& chosen, std::string& rel,
                     bool& copied, std::string& why) {
    copied = false;
    std::error_code ec;
    if (folder.empty()) {
        why = "the session folder is not known, so the file cannot be placed in it";
        return false;
    }
    if (!fs::is_regular_file(chosen, ec)) {
        why = chosen + " is not a file";
        return false;
    }
    const fs::path root = fs::weakly_canonical(folder, ec);
    const fs::path file = fs::weakly_canonical(chosen, ec);
    fs::path r;
    if (inside(root, file, r)) {
        rel = r.generic_string();
        return true;
    }
    const fs::path dir = root / "Audio Files";
    fs::create_directories(dir, ec);
    if (ec) {
        why = "cannot create " + dir.string() + ": " + ec.message();
        return false;
    }
    const fs::path to = free_name(dir, file.filename());
    fs::path part = to;
    part += ".part";
    fs::copy_file(file, part, fs::copy_options::overwrite_existing, ec);
    if (!ec) fs::rename(part, to, ec);
    if (ec) {
        std::error_code ignore;
        fs::remove(part, ignore);
        why = "cannot copy " + file.filename().string() + " into the session: " + ec.message();
        return false;
    }
    rel = to.lexically_relative(root).generic_string();
    copied = true;
    return true;
}

std::vector<BrowseItem> browse_audio(const std::string& dir) {
    std::vector<BrowseItem> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        const fs::path& p = it->path();
        const std::string name = p.filename().string();
        if (name.empty() || name[0] == '.') continue;
        std::error_code e2;
        if (it->is_directory(e2)) {
            out.push_back({p.string(), name, true});
        } else if (it->is_regular_file(e2)) {
            const std::string ext = lower(p.extension().string());
            if (ext == ".wav" || ext == ".bwf") out.push_back({p.string(), name, false});
        }
    }
    std::sort(out.begin(), out.end(), [](const BrowseItem& a, const BrowseItem& b) {
        if (a.directory != b.directory) return a.directory;
        return lower(a.name) < lower(b.name);
    });
    return out;
}

}  // namespace sonora::ui
