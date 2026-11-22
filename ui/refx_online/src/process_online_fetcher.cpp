// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_refx_online/process_online_fetcher.h"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/platform/process.h"

#ifndef _WIN32
#include <unistd.h>
#endif

namespace sonora::ui_refx_online {

namespace fs = std::filesystem;
using analyze::OnlineError;
using analyze::OnlineStage;

namespace {

constexpr const char* kStdoutName = ".stdout";
constexpr const char* kStderrName = ".stderr";
constexpr const char* kOutputName = "ref.wav";

bool default_is_root() {
#ifndef _WIN32
    return ::geteuid() == 0;
#else
    return false;
#endif
}

bool starts_with(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }

// The last `max` bytes of a file, read with one seek: a stdout of any size
// costs the same.
std::string read_tail(const std::string& path, std::size_t max) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const std::streamoff size = in.tellg();
    const std::streamoff from = size > std::streamoff(max) ? size - std::streamoff(max) : 0;
    in.seekg(from);
    std::string out(static_cast<std::size_t>(size - from), '\0');
    in.read(&out[0], std::streamsize(out.size()));
    out.resize(static_cast<std::size_t>(in.gcount()));
    return out;
}

std::uint32_t le32(const unsigned char* p) {
    return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 | std::uint32_t(p[3]) << 24;
}

bool is_unavailable(const std::string& tail) {
    for (const char* s : {"Private video", "Video unavailable", "not available", "has been removed"})
        if (tail.find(s) != std::string::npos) return true;
    return false;
}

}  // namespace

bool parse_download_percent(const std::string& line, int& percent) {
    if (!starts_with(line, "[download]")) return false;
    const char* p = line.c_str() + 10;
    while (*p == ' ') ++p;
    char* end = nullptr;
    const double v = std::strtod(p, &end);
    if (end == p || *end != '%' || !(v >= 0.0 && v <= 100.0)) return false;
    percent = static_cast<int>(v);
    return true;
}

bool is_convert_line(const std::string& line) { return starts_with(line, "[ExtractAudio]"); }

bool wav_duration_s(const std::string& path, double& seconds) {
    std::ifstream in(path, std::ios::binary);
    unsigned char h[12];
    if (!in.read(reinterpret_cast<char*>(h), 12) || std::string(reinterpret_cast<char*>(h), 4) != "RIFF" ||
        std::string(reinterpret_cast<char*>(h) + 8, 4) != "WAVE")
        return false;
    std::uint32_t byte_rate = 0;
    for (int chunks = 0; chunks < 64; ++chunks) {
        unsigned char c[8];
        if (!in.read(reinterpret_cast<char*>(c), 8)) return false;
        const std::string id(reinterpret_cast<char*>(c), 4);
        const std::uint32_t size = le32(c + 4);
        if (id == "fmt ") {
            unsigned char f[16];
            if (size < 16 || !in.read(reinterpret_cast<char*>(f), 16)) return false;
            byte_rate = le32(f + 8);
            in.seekg(std::streamoff(size - 16 + (size & 1)), std::ios::cur);
        } else if (id == "data") {
            if (byte_rate == 0) return false;
            seconds = double(size) / double(byte_rate);
            return true;
        } else {
            in.seekg(std::streamoff(size + (size & 1)), std::ios::cur);
        }
    }
    return false;
}

std::string scrub_links(std::string text) {
    for (std::size_t at = text.find("http"); at != std::string::npos; at = text.find("http", at)) {
        const bool link = text.compare(at, 7, "http://") == 0 || text.compare(at, 8, "https://") == 0;
        if (!link) {
            at += 4;
            continue;
        }
        std::size_t end = text.find_first_of(" \t\r\n\"'", at);
        if (end == std::string::npos) end = text.size();
        text.replace(at, end - at, "<link>");
        at += 6;
    }
    return text;
}

ProcessOnlineFetcher::ProcessOnlineFetcher(std::string exe, FetcherOptions options)
    : exe_(std::move(exe)), options_(std::move(options)) {
    if (!options_.is_root) options_.is_root = default_is_root;
}

// ChildProcess's destructor kills and reaps a group still running.
ProcessOnlineFetcher::~ProcessOnlineFetcher() = default;

void ProcessOnlineFetcher::fail(OnlineError e, const std::string& message) {
    status_ = {};
    status_.stage = OnlineStage::Failed;
    status_.error = e;
    status_.stderr_tail = message.substr(0, analyze::kOnlineStderrTailBytes);
}

OnlineError ProcessOnlineFetcher::start(const analyze::NormalizedUrl& url, const std::string& out_dir) {
    if (child_) return OnlineError::ToolFailed;
    if (options_.is_root()) {
        fail(OnlineError::ToolFailed, kRootRefusal);
        return OnlineError::ToolFailed;
    }
    out_dir_ = out_dir;
    stdout_path_ = (fs::path(out_dir) / kStdoutName).string();
    stderr_path_ = (fs::path(out_dir) / kStderrName).string();
    platform::ChildProcess::Options opt;
    opt.stdout_path = stdout_path_;
    opt.stderr_path = stderr_path_;
    opt.own_group = true;
    std::string error;
    child_ = platform::ChildProcess::spawn(analyze::online_fetch_argv(exe_, out_dir, url), opt, error);
    if (!child_) {
        fail(OnlineError::ToolFailed, scrub_links("could not start the downloader: " + error));
        return OnlineError::ToolFailed;
    }
    status_ = {};
    status_.stage = OnlineStage::Downloading;
    cancel_polls_ = -1;
    cancel_reason_ = OnlineError::None;
    cancel_message_.clear();
    return OnlineError::None;
}

void ProcessOnlineFetcher::cancel() {
    if (!child_ || cancel_polls_ >= 0) return;
    cancel_reason_ = OnlineError::Cancelled;
    child_->terminate();
    cancel_polls_ = 0;
}

analyze::OnlineStatus ProcessOnlineFetcher::poll() {
    if (!child_) return status_;
    if (cancel_polls_ >= 0) {
        // Not reaped until the group has had its SIGKILL: an exited leader
        // stays a zombie, so the group id cannot be reused by then.
        if (++cancel_polls_ >= options_.kill_after_polls) finish_cancel();
        return status_;
    }
    if (child_->running()) {
        read_progress();
        check_size();
        return status_;
    }
    finish_exit();
    return status_;
}

long long ProcessOnlineFetcher::group_id() const { return child_ ? static_cast<long long>(child_->pid()) : 0; }

void ProcessOnlineFetcher::read_progress() {
    std::istringstream in(read_tail(stdout_path_, kOnlineProgressTailBytes));
    std::string line;
    while (std::getline(in, line)) {
        int pct = 0;
        if (is_convert_line(line)) {
            status_.stage = OnlineStage::Converting;
            status_.percent = 0;
        } else if (status_.stage == OnlineStage::Downloading && parse_download_percent(line, pct)) {
            status_.percent = pct;
        }
    }
}

void ProcessOnlineFetcher::check_size() {
    long long total = 0;
    std::error_code ec;
    for (fs::directory_iterator it(out_dir_, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name == kStdoutName || name == kStderrName) continue;
        if (!fs::is_regular_file(it->symlink_status(ec))) continue;
        total += static_cast<long long>(it->file_size(ec));
    }
    if (total <= options_.max_bytes) return;
    cancel();
    cancel_reason_ = OnlineError::ToolFailed;
    cancel_message_ = kTooLargeRefusal;
}

void ProcessOnlineFetcher::finish_cancel() {
    child_->kill();
    child_->wait(-1);  // after SIGKILL to the group this returns at once
    child_.reset();
    fail(cancel_reason_, cancel_message_);
}

void ProcessOnlineFetcher::finish_exit() {
    read_progress();
    const bool ok = child_->exited_normally() && child_->exit_code() == 0;
    const int code = child_->exited_normally() ? child_->exit_code() : -child_->signal_number();
    child_.reset();
    if (!ok) {
        const std::string tail = scrub_links(read_tail(stderr_path_, analyze::kOnlineStderrTailBytes));
        fail(is_unavailable(tail) ? OnlineError::Unavailable : OnlineError::ToolFailed, tail);
        status_.exit_code = code;
        return;
    }
    const fs::path out = fs::path(out_dir_) / kOutputName;
    std::error_code ec;
    double seconds = 0.0;
    if (!fs::is_regular_file(fs::symlink_status(out, ec)) || !wav_duration_s(out.string(), seconds))
        return fail(OnlineError::ToolFailed, "the downloader wrote no WAV audio");
    if (static_cast<long long>(fs::file_size(out, ec)) > options_.max_bytes)
        return fail(OnlineError::ToolFailed, kTooLargeRefusal);
    if (seconds > options_.max_duration_s) return fail(OnlineError::ToolFailed, kTooLongRefusal);
    status_ = {};
    status_.stage = OnlineStage::Done;
    status_.percent = 100;
    status_.output_file = out.string();
}

ProcessOnlineFetcherFactory::ProcessOnlineFetcherFactory(std::string exe, FetcherOptions options)
    : exe_(std::move(exe)), options_(std::move(options)) {}

analyze::OnlineFetcher* ProcessOnlineFetcherFactory::create() {
    fetcher_ = std::make_unique<ProcessOnlineFetcher>(exe_, options_);
    return fetcher_.get();
}

}  // namespace sonora::ui_refx_online
