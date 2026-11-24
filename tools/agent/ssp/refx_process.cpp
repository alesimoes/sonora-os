// SPDX-License-Identifier: GPL-3.0-or-later
#include "refx_process.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <system_error>
#include <vector>

#include "sonora/platform/process.h"

namespace sonora::agent::ssp {
namespace fs = std::filesystem;
namespace {

constexpr int kExitUsage = 2;
constexpr int kExitCancelled = 130;   // ADR-0046
constexpr int kTermGraceMs = 2000;

// Both files go whatever happened: a report left on disk would outlive the
// call that asked for it.
struct Scratch {
    fs::path report, log;
    ~Scratch() {
        std::error_code ec;
        fs::remove(report, ec);
        fs::remove(log, ec);
    }
};

bool private_dir(const fs::path& dir, std::string& why) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec || !fs::is_directory(dir, ec)) {
        why = "the analyser's work directory cannot be created";
        return false;
    }
    fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace, ec);
    if (ec) {
        why = "the analyser's work directory cannot be made private";
        return false;
    }
    return true;
}

std::string join_roles(const std::vector<std::string>& roles) {
    std::string out;
    for (const std::string& r : roles) out += (out.empty() ? "" : ",") + r;
    return out;
}

// Ends the child's group: TERM, a bounded grace, then KILL.
void stop(platform::ChildProcess& child) {
    child.terminate();
    if (!child.wait(kTermGraceMs)) {
        child.kill();
        child.wait(-1);
    }
}

std::string exit_reason(platform::ChildProcess& child) {
    if (!child.exited_normally())
        return "the analyser stopped on signal " + std::to_string(child.signal_number());
    switch (child.exit_code()) {
    case kExitUsage: return "the analyser refused its arguments (a role or option it does not know)";
    case kExitCancelled: return "the analysis was cancelled";
    default:
        return "the analysis failed: the reference is not a readable mono or stereo WAV of at most "
               "10 minutes, or its separation failed";
    }
}

bool read_report(const fs::path& file, json::Value& report, std::string& why) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        why = "the analyser wrote no report";
        return false;
    }
    std::ostringstream text;
    text << in.rdbuf();
    json::Error e;
    if (!json::parse(text.str(), report, e)) {
        why = "the analyser's report is not JSON";
        return false;
    }
    return true;
}

}  // namespace

bool ProcessRefxAnalyzer::analyze(const RefxRequest& request, const CallContext& ctx,
                                  json::Value& report, std::string& why) {
    if (program_.empty()) {
        why = "sonora-analyze is not installed beside this server";
        return false;
    }
    std::error_code ec;
    const fs::path ref(request.reference);
    if (!ref.is_absolute() || !fs::is_regular_file(ref, ec)) {
        why = "the reference must be the absolute path of a WAV file on this machine; "
              "library ids are not available yet";
        return false;
    }
    if (work_dir_.empty() || !private_dir(work_dir_, why)) {
        if (work_dir_.empty()) why = "no cache directory for the analyser's work";
        return false;
    }
    Scratch scratch;
    const std::string stem = "refx-" + std::to_string(platform::current_process_id()) + "-" +
                             std::to_string(++runs_);
    scratch.report = fs::path(work_dir_) / (stem + ".json");
    scratch.log = fs::path(work_dir_) / (stem + ".log");

    std::vector<std::string> argv = {program_, "reference-fx", request.reference, "--out",
                                     scratch.report.string()};
    if (!request.roles.empty()) {
        argv.push_back("--roles");
        argv.push_back(join_roles(request.roles));
    }
    platform::ChildProcess::Options opt;
    opt.stdout_path = scratch.log.string();
    opt.stderr_path = scratch.log.string();
    opt.own_group = true;
    std::string error;
    std::unique_ptr<platform::ChildProcess> child = platform::ChildProcess::spawn(argv, opt, error);
    if (!child) {
        why = "sonora-analyze could not be started";
        return false;
    }
    for (;;) {
        if (ctx.cancelled()) {
            stop(*child);
            why = "the analysis was cancelled";
            return false;
        }
        if (child->wait(poll_ms_)) break;
    }
    if (!child->exited_normally() || child->exit_code() != 0) {
        why = exit_reason(*child);
        return false;
    }
    return read_report(scratch.report, report, why);
}

std::string default_refx_program() {
    const std::string dir = platform::executable_dir();
    if (dir.empty()) return {};
    std::error_code ec;
    const fs::path p = fs::path(dir) / "sonora-analyze";
    return fs::is_regular_file(p, ec) ? p.string() : std::string();
}

std::string default_refx_work_dir() {
    if (const char* x = std::getenv("XDG_CACHE_HOME"); x && *x && fs::path(x).is_absolute())
        return (fs::path(x) / "sonora" / "refx").string();
    if (const char* h = std::getenv("HOME"); h && *h)
        return (fs::path(h) / ".cache" / "sonora" / "refx").string();
    return {};
}

}  // namespace sonora::agent::ssp
