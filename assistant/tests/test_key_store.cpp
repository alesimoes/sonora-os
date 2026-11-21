// SPDX-License-Identifier: GPL-3.0-or-later
// The key file (ADR-0155 §5, ADR-0307 §5): 0600, its directory created
// owner-only, a wider mode refused, the path from XDG_CONFIG_HOME.
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "../src/net/file_key_store.h"
#include "sonora/assistant/key_store.h"

#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            std::exit(1);                                           \
        }                                                           \
    } while (0)

using namespace sonora::assistant;

namespace {
const std::string kKey = "sk-test-SECRET-1234567890";

void path_follows_xdg() {
    ::setenv("XDG_CONFIG_HOME", "/x/cfg", 1);
    CHECK(default_key_path() == "/x/cfg/sonora/assistant.key");
    ::setenv("XDG_CONFIG_HOME", "relative", 1);   // not absolute: ignored
    ::setenv("HOME", "/home/op", 1);
    CHECK(default_key_path() == "/home/op/.config/sonora/assistant.key");
    ::unsetenv("XDG_CONFIG_HOME");
    CHECK(default_key_path() == "/home/op/.config/sonora/assistant.key");
}

void round_trip_and_modes() {
    const std::string root = "/tmp/sonora_key_test_" + std::to_string(::getpid());
    const std::string dir = root + "/sonora";
    const std::string path = dir + "/assistant.key";
    FileKeyStore ks(path);
    std::string err, got;
    CHECK(!ks.has_key());
    CHECK(!ks.save("", err));
    CHECK(!ks.save("sk-a\nb", err));   // would split the credential header
    CHECK(ks.save(kKey, err));
    struct stat st {};
    CHECK(::stat(path.c_str(), &st) == 0);
    CHECK((st.st_mode & 0777) == 0600);
    CHECK(::stat(dir.c_str(), &st) == 0 && (st.st_mode & 0777) == 0700);
    CHECK(ks.load(got) && got == kKey);
    ::chmod(path.c_str(), 0644);
    CHECK(!ks.load(got) && got.empty());
    ::chmod(path.c_str(), 0600);
    CHECK(ks.has_key());
    ks.clear();
    CHECK(!ks.has_key());
    CHECK(::stat((path + ".tmp").c_str(), &st) != 0);
    ::rmdir(dir.c_str());
    ::rmdir(root.c_str());
}

void mask_never_shows_the_key() {
    const std::string m = mask_key(kKey);
    CHECK(m == "sk-...7890");
    CHECK(m.find("SECRET") == std::string::npos);
    CHECK(mask_key("short") == "****");
}
}  // namespace

int main() {
    path_follows_xdg();
    round_trip_and_modes();
    mask_never_shows_the_key();
    std::puts("assistant key store: ok");
    return 0;
}
