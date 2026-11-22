// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_refx_online/online_cache.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <vector>

namespace sonora::ui_refx_online {

namespace fs = std::filesystem;

namespace {

constexpr fs::perms kOwnerOnly = fs::perms::owner_all;

bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }

std::string new_uuid() {
    std::random_device rd;
    unsigned char b[16];
    for (unsigned char& x : b) x = static_cast<unsigned char>(rd() & 0xff);
    b[6] = static_cast<unsigned char>((b[6] & 0x0f) | 0x40);
    b[8] = static_cast<unsigned char>((b[8] & 0x3f) | 0x80);
    char s[37];
    std::snprintf(s, sizeof s, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0], b[1],
                  b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
    return s;
}

bool real_dir(const fs::path& p) {
    std::error_code ec;
    const fs::file_status st = fs::symlink_status(p, ec);
    return !ec && fs::is_directory(st);  // symlink_status: a link is never a directory here
}

bool real_file(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(fs::symlink_status(p, ec)) && !ec;
}

}  // namespace

bool is_uuid_name(const std::string& name) {
    if (name.size() != 36) return false;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? name[i] != '-' : !is_hex(name[i])) return false;
    }
    return true;
}

OnlineCache::OnlineCache(std::string cache_root)
    : online_((fs::path(std::move(cache_root)) / "online").lexically_normal().string()) {}

bool OnlineCache::create(std::string& dir, std::string& error) {
    std::error_code ec;
    const fs::path online(online_);
    if (fs::is_symlink(fs::symlink_status(online, ec))) {
        error = "the online cache is a symbolic link; refusing to use it";
        return false;
    }
    fs::create_directories(online, ec);
    if (ec || !real_dir(online)) {
        error = "could not create the online cache: " + ec.message();
        return false;
    }
    fs::permissions(online, kOwnerOnly, fs::perm_options::replace, ec);
    const fs::path d = online / new_uuid();
    if (!fs::create_directory(d, ec) || ec) {
        error = "could not create a download directory: " + ec.message();
        return false;
    }
    fs::permissions(d, kOwnerOnly, fs::perm_options::replace, ec);
    std::ofstream(d / kOnlineMarker) << "sonora online reference\n";
    if (ec || !real_file(d / kOnlineMarker)) {
        fs::remove_all(d, ec);
        error = "could not prepare the download directory";
        return false;
    }
    dir = d.string();
    return true;
}

bool OnlineCache::is_ours(const std::string& dir) const {
    const fs::path d = fs::path(dir).lexically_normal();
    if (d.parent_path() != fs::path(online_)) return false;
    if (!is_uuid_name(d.filename().string())) return false;
    if (!real_dir(fs::path(online_)) || !real_dir(d)) return false;
    return real_file(d / kOnlineMarker);
}

bool OnlineCache::remove(const std::string& dir) {
    if (!is_ours(dir)) return false;
    std::error_code ec;
    // remove_all does not follow symlinks: a link inside goes, its target stays.
    fs::remove_all(fs::path(dir).lexically_normal(), ec);
    return !ec;
}

bool OnlineCache::release(const std::string& dir, bool keep_audio) {
    if (!keep_audio) return remove(dir);
    if (!is_ours(dir)) return false;
    std::ofstream(fs::path(dir) / kOnlineKeep) << "kept by the user\n";
    return real_file(fs::path(dir) / kOnlineKeep);
}

int OnlineCache::remove_matching(bool include_kept) {
    std::error_code ec;
    if (!real_dir(fs::path(online_))) return 0;
    std::vector<std::string> doomed;
    for (fs::directory_iterator it(online_, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string d = it->path().string();
        if (!is_ours(d)) continue;
        if (!include_kept && real_file(it->path() / kOnlineKeep)) continue;
        doomed.push_back(d);
    }
    int removed = 0;
    for (const std::string& d : doomed)
        if (remove(d)) ++removed;
    return removed;
}

int OnlineCache::sweep() { return remove_matching(false); }

int OnlineCache::clear_all() { return remove_matching(true); }

}  // namespace sonora::ui_refx_online
