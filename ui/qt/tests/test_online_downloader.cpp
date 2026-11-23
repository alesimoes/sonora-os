// SPDX-License-Identifier: GPL-3.0-or-later
//
// The app's binding of online references (ADR-0350) against fake-ytdlp.sh:
// no network, no clock; every wait is bounded by a count of polls.
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <thread>

#include "assistant_hookup.h"
#include "online_downloader.h"
#include "refx_panel_model.h"
#include "refx_process_source.h"

using namespace sonora;
using namespace sonora::ui;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

const char* const kLink = "https://youtu.be/dQw4w9WgXcQ";
constexpr long kMaxPolls = 2000000;

void accept(MemoryOnlineRefsPrefs& p) {
    p.set_ack(analyze::kOnlineAckVersion, "2026-11-22");
    p.set_enabled(true);
}

std::string read_all(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

void off_spawns_nothing() {
    ::setenv("SONORA_YTDLP", FAKE_YTDLP, 1);
    MemoryOnlineRefsPrefs prefs;
    OnlineDownloader d(prefs);
    QTemporaryDir dir;
    analyze::OnlineFetcher* out = nullptr;
    CHECK(analyze::open_online_fetch({}, kLink, dir.path().toStdString(), d, out) ==
          analyze::OnlineError::Disabled);
    CHECK(d.create() == nullptr);  // asked directly, still refused
    CHECK(d.created() == 0);
    CHECK(d.tool_version() == "yt-dlp");
    ::unsetenv("SONORA_YTDLP");
}

void missing_tool_spawns_nothing() {
    ::unsetenv("SONORA_YTDLP");
    MemoryOnlineRefsPrefs prefs;
    accept(prefs);
    QTemporaryDir dir;
    prefs.set_ytdlp_path(dir.path().toStdString() + "/no-such-yt-dlp");
    OnlineDownloader d(prefs);
    CHECK(d.create() == nullptr);
    CHECK(d.created() == 0);
}

void fetch_ends_in_a_wav_with_the_version() {
    ::unsetenv("SONORA_YTDLP");
    ::setenv("FAKE_YTDLP_MODE", "ok", 1);
    MemoryOnlineRefsPrefs prefs;
    accept(prefs);
    QTemporaryDir dir;
    // The script is not executable in the tree: an executable copy.
    const std::string exe = dir.path().toStdString() + "/yt-dlp";
    std::ofstream(exe, std::ios::binary) << read_all(FAKE_YTDLP);
    ::chmod(exe.c_str(), 0755);
    prefs.set_ytdlp_path(exe);  // the preference, not PATH
    OnlineDownloader d(prefs, default_fetcher_options(), 1000000000);
    analyze::OnlinePrefs p;
    p.enabled = true;
    p.ack_version = analyze::kOnlineAckVersion;
    analyze::OnlineFetcher* f = nullptr;
    CHECK(analyze::open_online_fetch(p, kLink, dir.path().toStdString(), d, f) == analyze::OnlineError::None);
    CHECK(f != nullptr && d.created() == 1);
    if (!f) return;
    analyze::OnlineStatus st;
    for (long i = 0; i < kMaxPolls; ++i) {
        st = f->poll();
        if (st.stage == analyze::OnlineStage::Done || st.stage == analyze::OnlineStage::Failed) break;
        std::this_thread::yield();
    }
    CHECK(st.stage == analyze::OnlineStage::Done);
    struct stat sb {};
    CHECK(::stat(st.output_file.c_str(), &sb) == 0 && sb.st_size == 52);
    std::string v;
    for (long i = 0; i < kMaxPolls && (v = d.tool_version()) == "yt-dlp"; ++i) std::this_thread::yield();
    CHECK(v == "yt-dlp 2025.01.01");
    ::unsetenv("FAKE_YTDLP_MODE");
}

void bind_fills_the_deps() {
    MemoryOnlineRefsPrefs prefs;
    OnlineDownloader d(prefs);
    AssistantDeps deps;
    bind_online_downloader(deps, d);
    CHECK(deps.online_factory == &d);
    CHECK(deps.online_env.tool_version && deps.online_env.tool_version() == "yt-dlp");
    CHECK(default_fetcher_options().max_bytes == static_cast<long long>(kOnlineMaxAudioBytes));
    // The plan (Q8) refuses past 200 MB, the number the refusal text names.
    CHECK(kOnlineMaxAudioBytes == 200ull * 1024 * 1024);
    CHECK(default_fetcher_options().max_duration_s == 20.0 * 60.0);
}

// The analyzer is a fake that records its arguments.
struct Analyzer {
    QTemporaryDir dir;
    std::string exe, args, wav;
    Analyzer() {
        const std::string d = dir.path().toStdString();
        exe = d + "/fake-sonora-analyze";
        args = d + "/args";
        wav = d + "/ref.wav";
        std::ofstream(exe) << "#!/bin/sh\nfor a in \"$@\"; do echo \"$a\"; done > '" + args + "'\nexit 1\n";
        ::chmod(exe.c_str(), 0755);
        std::ofstream(wav) << "x";
    }
};

std::string run_panel(bool online) {
    Analyzer a;
    auto src = std::make_unique<ProcessRefxSource>(
        a.exe, [](const std::string&, const std::string&) { return std::uint64_t{1}; });
    ProcessRefxSource* raw = src.get();
    RefxPanelModel panel(RefxPanelModel::Hooks{[](const std::string&, std::string&) { return true; }},
                         std::move(src));
    if (online) {
        panel.analyse_online(QString::fromStdString(a.wav));
    } else {
        panel.setPath(QString::fromStdString(a.wav));
        panel.analyse();
    }
    raw->wait_for_child();
    return read_all(a.args);
}

void online_analysis_is_graded_lossy() {
    const std::string online = run_panel(true);
    CHECK(online.find("reference-fx\n") != std::string::npos);
    CHECK(online.find("--source-kind\nonline_lossy\n--codec-class\nlossy\n") != std::string::npos);
    const std::string local = run_panel(false);
    CHECK(local.find("reference-fx\n") != std::string::npos);
    CHECK(local.find("--source-kind") == std::string::npos);
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    off_spawns_nothing();
    missing_tool_spawns_nothing();
    fetch_ends_in_a_wav_with_the_version();
    bind_fills_the_deps();
    online_analysis_is_graded_lossy();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
