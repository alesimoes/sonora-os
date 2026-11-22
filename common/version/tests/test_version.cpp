// SPDX-License-Identifier: GPL-3.0-or-later
//
// The stamped values have the shapes ADR-0343 promises. That CMake and
// tools/build-id.sh agree is test-build-id.sh's.
#include <cstdio>
#include <cstring>
#include <string>

#include "sonora/version.h"

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

bool digits(const std::string& s, std::size_t from, std::size_t n) {
    if (s.size() < from + n) return false;
    for (std::size_t i = from; i < from + n; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
    }
    return true;
}

bool build_id_shape(const std::string& id) {
    if (id == "unknown") return true;
    if (!digits(id, 0, 8) || id.size() < 18 || id[8] != '.') return false;
    const std::string rest = id.substr(18);
    return rest.empty() || rest == "-dirty";
}

bool date_shape(const std::string& d) {
    return d == "unknown" ||
           (d.size() == 10 && digits(d, 0, 4) && d[4] == '-' && digits(d, 5, 2) && d[7] == '-' &&
            digits(d, 8, 2));
}

}  // namespace

int main() {
    const std::string version = sonora::version::version();
    const std::string id = sonora::version::build_id();
    const std::string date = sonora::version::commit_date();
    const std::string channel = sonora::version::channel();
    std::printf("version=%s build_id=%s commit_date=%s channel=%s\n", version.c_str(), id.c_str(),
                date.c_str(), channel.c_str());
    CHECK(!version.empty() && version[0] >= '0' && version[0] <= '9');
    CHECK(build_id_shape(id));
    CHECK(date_shape(date));
    CHECK(date == "unknown" ||
          (id.compare(0, 4, date, 0, 4) == 0 && id.compare(4, 2, date, 5, 2) == 0 &&
           id.compare(6, 2, date, 8, 2) == 0));
    CHECK(channel == "deb" || channel == "windows" || channel == "image" || channel == "dev" ||
          channel == "tgz");
    CHECK(std::strcmp(sonora::version::kLicenseSpdx, "GPL-3.0-or-later") == 0);
    return failures == 0 ? 0 : 1;
}
