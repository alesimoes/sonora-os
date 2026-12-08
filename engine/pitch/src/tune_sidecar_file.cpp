// SPDX-License-Identifier: GPL-3.0-or-later
// The sidecar on disk (ADR-0360 section 6): written whole or not at all, read
// back for the next edit and for Remove Unused Audio.
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <system_error>

#include "sonora/pitch/tune_sidecar.h"
#include "sonora/platform/file.h"
#include "sonora/platform/process.h"
#include "sonora/tune_render.h"
#include "tune_files.h"

namespace sonora {

namespace fs = std::filesystem;

bool read_text_file(const std::string& path, std::string& text, bool& exists, std::string& why) {
    std::error_code ec;
    exists = fs::exists(path, ec);
    if (ec) {
        why = "cannot look for " + path + ": " + ec.message();
        return false;
    }
    if (!exists) return true;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        why = "cannot read " + path + ": " + std::strerror(errno);
        return false;
    }
    text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (in.bad()) {
        why = "cannot read " + path;
        return false;
    }
    return true;
}

bool write_text_durably(const std::string& path, const std::string& text, std::string& why) {
    const fs::path target(path);
    const fs::path dir = target.has_parent_path() ? target.parent_path() : fs::path(".");
    // Ends in ".tmp" so Remove Unused Audio never offers a half-written one.
    const std::string tmp = (dir / (target.filename().string() + "." +
                                    std::to_string(platform::current_process_id()) + "-" +
                                    std::to_string(std::random_device{}()) + ".tmp"))
                                .string();
    std::FILE* f = platform::create_exclusive(tmp);
    if (!f) {
        why = "cannot write " + tmp + ": " + std::strerror(errno);
        return false;
    }
    const bool written = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    const bool synced = written && platform::sync_data(f);
    const bool closed = std::fclose(f) == 0;
    std::error_code ec;
    if (!written || !synced || !closed) {
        why = "cannot write " + tmp + ": " + std::strerror(errno);
        fs::remove(tmp, ec);
        return false;
    }
    fs::rename(tmp, target, ec);
    if (ec) {
        why = "cannot rename " + tmp + ": " + ec.message();
        fs::remove(tmp, ec);
        return false;
    }
    if (!platform::sync_directory(dir.string())) {
        why = "cannot sync " + dir.string() + ": " + std::strerror(errno);
        return false;
    }
    return true;
}

bool tune_sidecar_original(const std::string& text, std::string& original, std::string& why) {
    pitch::TuneSidecar sc;
    if (!pitch::read_tune_sidecar(text, sc, why)) return false;
    original = sc.original_path;
    return true;
}

}  // namespace sonora
