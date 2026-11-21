// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/runner_support.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/platform/process.h"

namespace sonora::ui_tone_match {

namespace fs = std::filesystem;

std::string resolve_analyzer(const std::string& given) {
    if (!given.empty()) return given;
    if (const char* env = std::getenv("SONORA_ANALYZE_EXE"); env && *env) return env;
    const std::string dir = platform::executable_dir();
    if (dir.empty()) return {};
#ifdef _WIN32
    return (fs::path(dir) / "sonora-analyze.exe").string();
#else
    return (fs::path(dir) / "sonora-analyze").string();
#endif
}

std::string scratch_path(const char* tag, const char* ext) {
    static std::atomic<unsigned> counter{0};
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec);
    return (dir / (std::string("sonora-tonematch-") + tag + "-" + std::to_string(tick) + "-" +
                   std::to_string(counter++) + ext))
        .string();
}

std::string read_whole_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string first_text_line(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
        if (!line.empty() && line.find_first_not_of(" \t\r") != std::string::npos) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            return line;
        }
    return {};
}

void TailReader::read(std::vector<std::string>& lines) {
    std::ifstream in(path_, std::ios::binary);
    if (!in) return;
    in.seekg(0, std::ios::end);
    const auto end = static_cast<std::size_t>(in.tellg());
    if (end < offset_) reset();  // truncated: start over
    if (end == offset_) return;
    in.seekg(static_cast<std::streamoff>(offset_));
    std::string fresh(end - offset_, '\0');
    in.read(fresh.data(), static_cast<std::streamsize>(fresh.size()));
    offset_ += static_cast<std::size_t>(in.gcount());
    carry_ += fresh.substr(0, static_cast<std::size_t>(in.gcount()));
    std::size_t from = 0, nl;
    while ((nl = carry_.find('\n', from)) != std::string::npos) {
        lines.push_back(carry_.substr(from, nl - from));
        from = nl + 1;
    }
    carry_.erase(0, from);
}

}  // namespace sonora::ui_tone_match
