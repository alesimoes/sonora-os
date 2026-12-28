// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_drum_kit/audio_browser.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#include "sonora/audio_file_reader.h"

namespace sonora::ui_drum_kit {
namespace fs = std::filesystem;

namespace {

std::string home_folder() {
    for (const char* var : {"HOME", "USERPROFILE"})
        if (const char* v = std::getenv(var); v && *v) return v;
    return "/";
}

bool is_folder(const fs::path& p) {
    std::error_code ec;
    return fs::is_directory(p, ec);
}

}  // namespace

void AudioBrowser::go(const std::string& path) {
    fs::path p = path.empty() ? fs::path(home_folder()) : fs::path(path);
    while (!is_folder(p) && p.has_relative_path()) p = p.parent_path();
    if (!is_folder(p)) p = home_folder();
    folder_ = p.string();
    entries_.clear();
    std::error_code ec;
    for (fs::directory_iterator it(p, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name.empty() || name.front() == '.') continue;
        std::string ext = it->path().extension().string();
        if (!ext.empty()) ext.erase(0, 1);
        const bool folder = is_folder(it->path());
        if (!folder && !readable_audio_extension(ext)) continue;
        entries_.push_back({name, it->path().string(), folder});
    }
    std::sort(entries_.begin(), entries_.end(), [](const BrowserEntry& a, const BrowserEntry& b) {
        return a.folder != b.folder ? a.folder : a.name < b.name;
    });
}

void AudioBrowser::up() {
    const fs::path p(folder_);
    if (p.has_relative_path()) go(p.parent_path().string());
}

std::vector<Place> AudioBrowser::places() {
    std::vector<Place> out{{"Home", home_folder()}};
    for (const char* dir : {"/media", "/run/media", "/mnt"})
        if (is_folder(dir)) out.push_back({dir, dir});
    return out;
}

}  // namespace sonora::ui_drum_kit
