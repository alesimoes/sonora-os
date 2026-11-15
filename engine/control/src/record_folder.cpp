// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/record_folder.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>
#include <system_error>

#include "sonora/api/engine_settings.h"
#include "sonora/platform/file.h"
#include "sonora/platform/process.h"

namespace sonora {

namespace fs = std::filesystem;

bool check_record_folder(const std::string& folder, std::string& why) {
    if (!api::is_absolute_folder(folder)) {
        why = "record folder \"" + folder + "\" is not an absolute folder";
        return false;
    }
    std::error_code ec;
    fs::path p = fs::path(folder).lexically_normal();
    if (p.filename().empty()) p = p.parent_path();   // a trailing '/'
    if (!fs::is_directory(p, ec)) {
        // Only the last component is made. A drive that is not plugged in
        // leaves its mount point, an ordinary folder on the system disk:
        // making the missing folders under it would record the takes there,
        // and they would vanish under the drive when it is mounted.
        const fs::path parent = p.parent_path();
        if (!fs::is_directory(parent, ec)) {
            why = "record folder " + folder + " cannot be made: " + parent.string() +
                  " is not there (is its drive plugged in?)";
            return false;
        }
        fs::create_directory(p, ec);
        if (ec || !fs::is_directory(p, ec)) {
            why = "record folder " + folder + " cannot be made" +
                  (ec ? ": " + ec.message() : std::string(": something else is there"));
            return false;
        }
    }
    // Permission bits do not say it (a read-only mount, a full card, root in
    // a container): creating a file does.
    const std::string probe = (fs::path(folder) / (".sonora-write-test-" +
                                                   std::to_string(platform::current_process_id()) +
                                                   "-" + std::to_string(std::random_device{}())))
                                  .string();
    std::FILE* f = platform::create_exclusive(probe);
    if (f == nullptr) {
        why = "record folder " + folder + " cannot be written: " + std::strerror(errno);
        return false;
    }
    std::fclose(f);
    fs::remove(probe, ec);
    return true;
}

std::string start_session_root(const std::string& record_folder,
                               const std::string& sessions_root, std::string& notice) {
    notice.clear();
    if (record_folder.empty()) return sessions_root;
    std::string why;
    if (check_record_folder(record_folder, why)) return record_folder;
    notice = why + "; this session is made in " + sessions_root + " instead";
    return sessions_root;
}

}  // namespace sonora
