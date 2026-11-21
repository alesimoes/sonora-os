// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/presets/disk_preset_files.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

#include "sonora/platform/file.h"

namespace sonora::presets {
namespace fs = std::filesystem;

bool DiskPresetFiles::list(const std::string& dir, std::vector<std::string>& names,
                           std::string& error) const {
    std::error_code ec;
    if (!fs::exists(dir, ec)) return true;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code sec;
        if (it->is_regular_file(sec)) names.push_back(it->path().filename().string());
    }
    if (ec) {
        error = dir + ": " + ec.message();
        return false;
    }
    return true;
}

bool DiskPresetFiles::read(const std::string& path, std::size_t max_bytes, std::string& out,
                           std::string& error) const {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec) {
        error = ec.message();
        return false;
    }
    if (size > max_bytes) {
        error = "file larger than " + std::to_string(max_bytes) + " bytes";
        return false;
    }
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        error = std::strerror(errno);
        return false;
    }
    // One byte past the cap tells a file that grew since file_size().
    out.assign(static_cast<std::size_t>(size) + 1, '\0');
    const std::size_t got = std::fread(&out[0], 1, out.size(), f);
    const bool bad = std::ferror(f) != 0;
    std::fclose(f);
    if (bad || got > max_bytes) {
        error = bad ? "read error" : "file grew while read";
        return false;
    }
    out.resize(got);
    return true;
}

bool DiskPresetFiles::write_atomic(const std::string& dir, const std::string& name,
                                   std::string_view bytes, std::string& error) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) {
        error = dir + ": " + ec.message();
        return false;
    }
    // A leftover temp from a killed writer is ours to replace; the exclusive
    // create then guarantees no other writer shares this one.
    const std::string tmp = dir + "/." + name + ".tmp";
    fs::remove(tmp, ec);
    std::FILE* f = platform::create_exclusive(tmp);
    if (!f) {
        error = tmp + ": " + std::strerror(errno);
        return false;
    }
    const bool wrote = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    const bool synced = wrote && platform::sync_data(f);
    const bool closed = std::fclose(f) == 0;
    if (!wrote || !synced || !closed) {
        error = "could not write " + name;
        fs::remove(tmp, ec);
        return false;
    }
    fs::rename(tmp, dir + "/" + name, ec);
    if (ec) {
        error = name + ": " + ec.message();
        fs::remove(tmp, ec);
        return false;
    }
    if (!platform::sync_directory(dir)) {
        error = "saved, but the folder could not be synced";
        return false;
    }
    return true;
}

bool DiskPresetFiles::remove(const std::string& path, std::string& error) {
    std::error_code ec;
    if (!fs::remove(path, ec)) {
        error = ec ? ec.message() : "no such file";
        return false;
    }
    return true;
}

PresetDirs system_preset_dirs(const std::string& data_root) {
    PresetDirs d;
    d.factory = data_root + "/presets";
    const std::string config = platform::user_config_dir();
    if (!config.empty()) d.user = config + "/presets";
    return d;
}

}  // namespace sonora::presets
