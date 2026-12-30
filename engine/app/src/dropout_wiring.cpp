// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dropout_wiring.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>

#include "sonora/audio_backend.h"
#include "sonora/platform/file.h"
#include "sonora/session.h"

namespace sonora {

namespace {

constexpr uintmax_t kLogBytes = 1 << 20;

std::string wall_time() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        now.time_since_epoch())
                        .count() %
                    1000;
    std::tm local{};
    ::localtime_r(&seconds, &local);
    char date[32];
    std::strftime(date, sizeof date, "%Y-%m-%d %H:%M:%S", &local);
    char text[64];
    std::snprintf(text, sizeof text, "%s.%03d", date, static_cast<int>(ms));
    return text;
}

std::string system_load() {
    double load[1] = {0.0};
    if (::getloadavg(load, 1) != 1) return "unknown";
    char text[32];
    std::snprintf(text, sizeof text, "%.1f", load[0]);
    return text;
}

}  // namespace

void append_dropout_line(const std::string& path, const std::string& line) {
    if (path.empty()) return;
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    const uintmax_t size = fs::file_size(path, ec);
    if (!ec && size > kLogBytes) fs::rename(path, path + ".1", ec);
    std::ofstream out(path, std::ios::app);
    out << line << '\n';
}

std::unique_ptr<DropoutLogger> start_dropout_log(BlockStampTap& tap, Session& session,
                                                 const backend::AudioBackend& audio,
                                                 const SessionActivity& activity,
                                                 uint32_t sample_rate) {
    DropoutLogSources sources;
    sources.counts = [&session, &audio]() {
        DropoutCounts c;
        c.xruns = audio.xruns();
        c.clock_steps = audio.clock_discontinuities();
        c.capture_overruns = session.disk().total_overruns();
        c.boundary_overruns = session.boundary_overruns();
        c.playback_misses = session.playback_misses();
        return c;
    };
    sources.wall_time = wall_time;
    sources.system_load = system_load;
    const std::string cache = platform::user_cache_dir();
    const std::string path = cache.empty() ? std::string() : cache + "/dropouts.log";
    sources.write = [path](const std::string& line) {
        std::fprintf(stderr, "%s\n", line.c_str());
        append_dropout_line(path, line);
    };
    sources.activity = &activity;
    sources.sample_rate = sample_rate;
    auto logger = std::make_unique<DropoutLogger>(tap, std::move(sources));
    logger->start();
    return logger;
}

}  // namespace sonora
