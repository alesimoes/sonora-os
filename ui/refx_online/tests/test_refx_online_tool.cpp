// SPDX-License-Identifier: GPL-3.0-or-later
//
// Finding the downloader (SONORA_YTDLP, then the preference, then PATH;
// missing says so plainly) and reading its version (old = ToolTooOld),
// against the fake downloader. No network.
#include <fstream>

#include "refx_online_test_support.h"
#include "sonora/ui_refx_online/online_tool.h"

using namespace sonora;
using namespace sonora::ui_refx_online;
using namespace sonora::ui_refx_online::test;

namespace {

int test_lookup_order() {
    ScratchRoot root;
    const std::string fake = install_fake(root.path);
    const std::string bin = fs::path(fake).parent_path().string();
    const fs::path other = root.path / "other";
    fs::create_directories(other);
    const std::string other_exe = (other / "yt-dlp").string();
    fs::copy_file(fake, other_exe);
    fs::permissions(other_exe, fs::perms::owner_all, fs::perm_options::replace);

    std::string exe, why;
    ToolLookup l;
    l.path_env = "/nonexistent:" + bin;
    CHECK(resolve_ytdlp(l, exe, why) == analyze::OnlineError::None && exe == fake);
    l.pref_path = other_exe;
    CHECK(resolve_ytdlp(l, exe, why) == analyze::OnlineError::None && exe == other_exe);
    l.env_override = fake;
    CHECK(resolve_ytdlp(l, exe, why) == analyze::OnlineError::None && exe == fake);

    // A path given but not executable: missing, naming it, no fall-through.
    l.env_override = (root.path / "nothing-here").string();
    CHECK(resolve_ytdlp(l, exe, why) == analyze::OnlineError::ToolMissing);
    CHECK(exe.empty() && why.find("nothing-here") != std::string::npos);
    std::ofstream(root.path / "not-exec") << "#!/bin/sh\n";
    l.env_override = (root.path / "not-exec").string();
    CHECK(resolve_ytdlp(l, exe, why) == analyze::OnlineError::ToolMissing);
    return 0;
}

int test_missing_message() {
    ToolLookup l;
    l.path_env = ":relative/dir:/nonexistent";  // an empty or relative entry is never searched
    std::string exe, why;
    CHECK(resolve_ytdlp(l, exe, why) == analyze::OnlineError::ToolMissing);
    CHECK(why == kToolMissingMessage);
    CHECK(why.find("yt-dlp") != std::string::npos);
    return 0;
}

int test_versions() {
    int y = 0, m = 0, d = 0;
    CHECK(parse_ytdlp_version("2025.01.01", y, m, d) && y == 2025 && m == 1 && d == 1);
    CHECK(parse_ytdlp_version("2024.12.31.231512", y, m, d) && d == 31);
    CHECK(!parse_ytdlp_version("yt-dlp 2025.01.01", y, m, d));
    CHECK(!parse_ytdlp_version("2025.13.01", y, m, d));
    CHECK(!parse_ytdlp_version("2025.01.01x", y, m, d));
    CHECK(compare_ytdlp_version("2025.01.01", kYtdlpMinVersion) > 0);
    CHECK(compare_ytdlp_version("2020.01.01", kYtdlpMinVersion) < 0);
    CHECK(compare_ytdlp_version(kYtdlpMinVersion, kYtdlpMinVersion) == 0);
    CHECK(compare_ytdlp_version("garbage", "2020.01.01") < 0);
    return 0;
}

int probe(const std::string& exe, const fs::path& dir, const char* version, ToolProbe::State& out,
          std::string& seen) {
    ::setenv("FAKE_YTDLP_VERSION", version, 1);
    ToolProbe p(5000000);
    std::string error;
    CHECK(p.start(exe, dir.string(), error));
    ToolProbe::State s = p.poll();
    for (long i = 0; i < 5000000 && s == ToolProbe::State::Running; ++i) {
        std::this_thread::yield();
        s = p.poll();
    }
    out = s;
    seen = p.version();
    return 0;
}

int test_probe() {
    ScratchRoot root;
    const std::string fake = install_fake(root.path);
    ToolProbe::State s = ToolProbe::State::Running;
    std::string seen;
    if (int r = probe(fake, root.path, "2025.01.01", s, seen)) return r;
    CHECK(s == ToolProbe::State::Ok && seen == "2025.01.01");
    if (int r = probe(fake, root.path, "2020.01.01", s, seen)) return r;
    CHECK(s == ToolProbe::State::TooOld && seen == "2020.01.01");
    if (int r = probe(fake, root.path, "not a version", s, seen)) return r;
    CHECK(s == ToolProbe::State::Failed);
    CHECK(!fs::exists(root.path / ".version"));
    // A tool that never answers is killed after the poll count.
    {
        const fs::path hang = root.path / "bin" / "hang";
        std::ofstream(hang) << "#!/bin/sh\nwhile :; do sleep 1; done\n";
        fs::permissions(hang, fs::perms::owner_all, fs::perm_options::replace);
        ToolProbe p(3);
        std::string error;
        CHECK(p.start(hang.string(), root.path.string(), error));
        ToolProbe::State st = ToolProbe::State::Running;
        for (int i = 0; i < 10 && st == ToolProbe::State::Running; ++i) st = p.poll();
        CHECK(st == ToolProbe::State::Failed);
    }
    ::unsetenv("FAKE_YTDLP_VERSION");
    return 0;
}

}  // namespace

int main() {
    if (int r = test_lookup_order()) return r;
    if (int r = test_missing_message()) return r;
    if (int r = test_versions()) return r;
    if (int r = test_probe()) return r;
    std::puts("refx online tool: ok");
    return 0;
}
