// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_refx_online/online_tool.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/platform/process.h"

namespace sonora::ui_refx_online {

namespace fs = std::filesystem;

namespace {

bool executable_file(const std::string& path) {
    std::error_code ec;
    const fs::file_status st = fs::status(path, ec);
    if (ec || !fs::is_regular_file(st)) return false;
    const fs::perms p = st.permissions();
    return (p & (fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec)) != fs::perms::none;
}

std::string search_path(const std::string& path_env, const char* name) {
#ifdef _WIN32
    const char sep = ';';
#else
    const char sep = ':';
#endif
    std::size_t at = 0;
    while (at <= path_env.size()) {
        const std::size_t end = path_env.find(sep, at);
        const std::string dir = path_env.substr(at, end == std::string::npos ? std::string::npos : end - at);
        // An empty entry means the current directory: never searched, so a
        // file planted where Sonora happens to run is never picked up.
        if (!dir.empty() && fs::path(dir).is_absolute()) {
            const std::string candidate = (fs::path(dir) / name).string();
            if (executable_file(candidate)) return candidate;
        }
        if (end == std::string::npos) break;
        at = end + 1;
    }
    return {};
}

std::string read_first_line(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::string line;
    std::getline(in, line);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    return line;
}

}  // namespace

ToolLookup tool_lookup_from_environment(const analyze::OnlinePrefs& prefs) {
    ToolLookup l;
    if (const char* e = std::getenv("SONORA_YTDLP"); e && *e) l.env_override = e;
    l.pref_path = prefs.ytdlp_path;
    if (const char* p = std::getenv("PATH")) l.path_env = p;
    return l;
}

analyze::OnlineError resolve_ytdlp(const ToolLookup& lookup, std::string& exe, std::string& why) {
    exe.clear();
    for (const std::string* given : {&lookup.env_override, &lookup.pref_path}) {
        if (given->empty()) continue;
        if (executable_file(*given)) {
            exe = *given;
            return analyze::OnlineError::None;
        }
        why = std::string(kToolMissingMessage) + " (not an executable file: " + *given + ")";
        return analyze::OnlineError::ToolMissing;
    }
    exe = search_path(lookup.path_env, "yt-dlp");
    if (!exe.empty()) return analyze::OnlineError::None;
    why = kToolMissingMessage;
    return analyze::OnlineError::ToolMissing;
}

bool parse_ytdlp_version(const std::string& text, int& year, int& month, int& day) {
    int y = 0, m = 0, d = 0, used = 0;
    if (std::sscanf(text.c_str(), "%4d.%2d.%2d%n", &y, &m, &d, &used) != 3) return false;
    if (y < 2000 || m < 1 || m > 12 || d < 1 || d > 31) return false;
    const char rest = text.c_str()[used];
    if (rest != '\0' && rest != '.') return false;
    year = y;
    month = m;
    day = d;
    return true;
}

int compare_ytdlp_version(const std::string& a, const std::string& b) {
    int ay = 0, am = 0, ad = 0, by = 0, bm = 0, bd = 0;
    const bool pa = parse_ytdlp_version(a, ay, am, ad);
    const bool pb = parse_ytdlp_version(b, by, bm, bd);
    if (!pa || !pb) return int(pa) - int(pb);
    const long ka = ay * 10000L + am * 100L + ad, kb = by * 10000L + bm * 100L + bd;
    return ka < kb ? -1 : (ka > kb ? 1 : 0);
}

ToolProbe::ToolProbe(int max_polls) : max_polls_(max_polls) {}

ToolProbe::~ToolProbe() {
    child_.reset();
    std::error_code ec;
    if (out_path_.empty()) return;
    fs::remove(out_path_, ec);
    fs::remove(out_path_ + "-err", ec);
}

bool ToolProbe::start(const std::string& exe, const std::string& scratch_dir, std::string& error) {
    out_path_ = (fs::path(scratch_dir) / ".version").string();
    platform::ChildProcess::Options opt;
    opt.stdout_path = out_path_;
    opt.stderr_path = out_path_ + "-err";
    opt.own_group = true;
    child_ = platform::ChildProcess::spawn({exe, "--version"}, opt, error);
    polls_ = 0;
    version_.clear();
    state_ = child_ ? State::Running : State::Failed;
    return child_ != nullptr;
}

ToolProbe::State ToolProbe::poll() {
    if (state_ != State::Running) return state_;
    if (child_->running()) {
        if (++polls_ < max_polls_) return State::Running;
        child_->kill();
        child_->wait(-1);  // SIGKILL to the group: it ends now, so this reaps at once
        state_ = State::Failed;
        return state_;
    }
    state_ = finish();
    return state_;
}

ToolProbe::State ToolProbe::finish() {
    if (!child_->exited_normally() || child_->exit_code() != 0) return State::Failed;
    version_ = read_first_line(out_path_);
    int y = 0, m = 0, d = 0;
    if (!parse_ytdlp_version(version_, y, m, d)) return State::Failed;
    return compare_ytdlp_version(version_, kYtdlpMinVersion) < 0 ? State::TooOld : State::Ok;
}

}  // namespace sonora::ui_refx_online
