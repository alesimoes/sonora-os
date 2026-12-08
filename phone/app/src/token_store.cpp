// SPDX-License-Identifier: GPL-3.0-or-later
#include "token_store.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>

namespace sonora::phone {

namespace {

void make_parents(const std::string& path) {
    for (std::size_t at = path.find('/', 1); at != std::string::npos; at = path.find('/', at + 1)) {
        ::mkdir(path.substr(0, at).c_str(), 0700);   // existing ones are left as they are
    }
}

}  // namespace

std::string default_token_path() {
    const char* config = std::getenv("XDG_CONFIG_HOME");
    if (config != nullptr && config[0] == '/') return std::string(config) + "/sonora/phone-token";
    const char* home = std::getenv("HOME");
    if (home != nullptr && home[0] == '/') return std::string(home) + "/.config/sonora/phone-token";
    return {};
}

std::string load_token(const std::string& path) {
    const int fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return {};
    struct stat info {};
    const bool private_file = ::fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_uid == ::geteuid() &&
                              (info.st_mode & 077) == 0;
    char buf[64] = {};
    const ssize_t n = private_file ? ::read(fd, buf, sizeof buf) : -1;
    ::close(fd);
    if (n <= 0) return {};
    const std::string token(buf, static_cast<std::size_t>(n));
    return is_token(token) ? token : std::string();
}

bool store_token(const std::string& path, const std::string& token) {
    if (path.empty()) return false;
    make_parents(path);
    const std::string temporary = path + ".new";
    ::unlink(temporary.c_str());
    const int fd = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    bool written = false;
    if (fd >= 0) {
        written = ::write(fd, token.data(), token.size()) == static_cast<ssize_t>(token.size()) && ::fsync(fd) == 0;
        written = ::close(fd) == 0 && written;
    }
    if (written && std::rename(temporary.c_str(), path.c_str()) == 0) return true;
    ::unlink(temporary.c_str());
    ::unlink(path.c_str());
    return false;
}

}  // namespace sonora::phone
