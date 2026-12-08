// SPDX-License-Identifier: GPL-3.0-or-later
#include "stats_log.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <utility>

namespace sonora::phone {

namespace {

void make_parents(const std::string& path) {
    for (std::size_t at = path.find('/', 1); at != std::string::npos; at = path.find('/', at + 1)) {
        ::mkdir(path.substr(0, at).c_str(), 0700);   // existing ones are left as they are
    }
}

std::string utc_now() {
    const std::time_t t = std::time(nullptr);
    std::tm parts{};
    char buf[32] = {};
    if (::gmtime_r(&t, &parts) == nullptr) return "-";
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &parts);
    return buf;
}

}  // namespace

std::string default_stats_path() {
    const char* cache = std::getenv("XDG_CACHE_HOME");
    if (cache != nullptr && cache[0] == '/') return std::string(cache) + "/sonora/phone-stats.log";
    const char* home = std::getenv("HOME");
    if (home != nullptr && home[0] == '/') return std::string(home) + "/.cache/sonora/phone-stats.log";
    return {};
}

StatsLog::StatsLog(std::string path, std::size_t max_bytes, uint64_t min_gap_ns)
    : path_(std::move(path)), max_bytes_(max_bytes), min_gap_ns_(min_gap_ns) {}

void StatsLog::rotate_if_full() {
    struct stat info {};
    if (::lstat(path_.c_str(), &info) != 0 || static_cast<std::size_t>(info.st_size) < max_bytes_) return;
    std::rename(path_.c_str(), (path_ + ".1").c_str());
}

bool StatsLog::append(const std::string& line, uint64_t now_ns) {
    if (path_.empty()) return false;
    if (wrote_ && now_ns - last_ns_ < min_gap_ns_) return false;
    last_ns_ = now_ns;
    wrote_ = true;
    make_parents(path_);
    rotate_if_full();
    const int fd = ::open(path_.c_str(), O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
    if (fd < 0) return false;
    ::fchmod(fd, 0600);   // a file made by hand with wider rights is narrowed
    const std::string text = utc_now() + " " + line + "\n";
    const bool ok = ::write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size());
    ::close(fd);
    return ok;
}

}  // namespace sonora::phone
