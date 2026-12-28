// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/drumkit/kit_library.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <tuple>
#include <utility>

#include "sonora/drumkit/kit_file.h"
#include "sonora/platform/file.h"

namespace sonora::drumkit {
namespace fs = std::filesystem;

namespace {

std::string dot_extension() { return std::string(".") + kKitExtension; }

void list_folder(const std::string& folder, KitOrigin origin, std::vector<KitEntry>& out) {
    if (folder.empty()) return;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path& p = it->path();
        // The hidden ones are write_kit()'s temporaries.
        if (p.extension().string() != dot_extension() || p.filename().string().front() == '.') continue;
        KitEntry e;
        e.path = p.string();
        e.origin = origin;
        platform::PathStatus st;
        if (platform::path_status(e.path, st)) {
            if (!st.regular) continue;
            e.bytes = st.size;
            e.modified_ns = st.modified_ns;
        }
        std::string why;
        if (!read_kit_info(e.path, e.info, why)) {
            e.problem = why.empty() ? "the kit file cannot be read" : why;
            e.info = KitInfo();
            e.info.name = p.stem().string();
        }
        out.push_back(std::move(e));
    }
}

// Letters and digits of the name, then a hash of all of it (FNV-1a): no typed
// text becomes a path, and names that differ only in accents or punctuation
// keep their own files.
std::string file_name(const std::string& name) {
    std::string slug;
    for (char c : name) {
        const bool upper = c >= 'A' && c <= 'Z';
        const bool plain = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (upper) {
            slug.push_back(static_cast<char>(c - 'A' + 'a'));
        } else if (plain) {
            slug.push_back(c);
        } else if (!slug.empty() && slug.back() != '-') {
            slug.push_back('-');
        }
        if (slug.size() == 32) break;
    }
    while (!slug.empty() && slug.back() == '-') slug.pop_back();
    std::uint64_t h = 14695981039346656037ull;
    for (char c : name) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    std::string hex;
    for (int shift = 60; shift >= 0; shift -= 4) hex.push_back("0123456789abcdef"[(h >> shift) & 15]);
    return (slug.empty() ? std::string("kit") : slug) + "-" + hex + dot_extension();
}

}  // namespace

KitFolders system_kit_folders() {
    KitFolders f;
    const std::string data = platform::user_data_dir();
    if (!data.empty()) f.user = (fs::path(data) / "drum-kits").string();
    return f;
}

std::vector<KitEntry> list_kits(const KitFolders& folders) {
    std::vector<KitEntry> out;
    list_folder(folders.factory, KitOrigin::Factory, out);
    list_folder(folders.user, KitOrigin::User, out);
    std::sort(out.begin(), out.end(), [](const KitEntry& a, const KitEntry& b) {
        const bool ua = a.origin == KitOrigin::User, ub = b.origin == KitOrigin::User;
        return std::tie(ua, a.info.name, a.path) < std::tie(ub, b.info.name, b.path);
    });
    return out;
}

bool save_kit(const KitFolders& folders, const DrumKit& kit, bool replace, std::string& path, bool& taken,
              std::string& error) {
    taken = false;
    if (folders.user.empty()) {
        error = "there is no folder on this computer to keep kits in";
        return false;
    }
    if (!check_kit(kit, error)) return false;
    const std::string target = (fs::path(folders.user) / file_name(kit.name)).string();
    std::error_code ec;
    if (!replace && fs::exists(target, ec)) {
        taken = true;
        error = "there is already a kit with this name";
        return false;
    }
    if (!write_kit(target, kit, error)) return false;
    path = target;
    return true;
}

bool remove_kit(const KitFolders& folders, const std::string& path, std::string& error) {
    const fs::path p = fs::path(path).lexically_normal();
    // Compared through a file in it, so a trailing slash does not matter.
    const fs::path user = (fs::path(folders.user) / "x").lexically_normal().parent_path();
    if (folders.user.empty() || p.parent_path() != user || p.extension().string() != dot_extension()) {
        error = "only a kit in this computer's kit folder can be deleted";
        return false;
    }
    std::error_code ec;
    if (!fs::remove(p, ec)) {
        error = ec ? "the kit cannot be deleted: " + ec.message() : std::string("the kit is not there");
        return false;
    }
    return true;
}

}  // namespace sonora::drumkit
