// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/agent_files.h"

#include <filesystem>
#include <system_error>

#include "sonora/api/agent_control.h"
#include "sonora/session_files/session_folder.h"

namespace sonora {

namespace fs = std::filesystem;

namespace {

fs::path normal(const std::string& p) {
    std::error_code ec;
    fs::path a = fs::absolute(p, ec);
    if (ec) a = p;
    a = a.lexically_normal();
    if (a.filename().empty()) a = a.parent_path();
    return a;
}

bool inside(const fs::path& path, const fs::path& dir) {
    const fs::path rel = path.lexically_relative(dir);
    return !rel.empty() && *rel.begin() != ".." && rel != ".";
}

}  // namespace

std::string agent_take_source_refusal(const std::string& active_folder, const std::string& path,
                                      bool takes_in_flight) {
    if (!takes_in_flight || active_folder.empty()) return {};
    const fs::path audio = normal(active_folder) / session_files::kAudioDir;
    const fs::path p = normal(path);
    if (p == audio || inside(p, audio)) {
        return std::string(api::kAgentRecording) + ": a take in progress writes in " +
               audio.string();
    }
    return {};
}

bool agent_trash(const std::string& session_folder, const std::string& active_folder,
                 const std::string& path, bool takes_in_flight, std::string& moved_to,
                 std::string& why) {
    moved_to.clear();
    why = agent_take_source_refusal(active_folder, path, takes_in_flight);
    if (!why.empty()) return false;
    const fs::path folder = normal(session_folder);
    const fs::path p = normal(path);
    const fs::path trash = folder / kAgentTrashDir;
    if (!inside(p, folder) || p == trash || inside(p, trash)) {
        why = std::string(api::kAgentPolicy) + ": " + p.string() + " is not in the session " +
              folder.string();
        return false;
    }
    std::error_code ec;
    if (!fs::exists(fs::symlink_status(p, ec))) return true;
    fs::create_directories(trash, ec);
    if (ec) {
        why = std::string(api::kAgentPolicy) + ": no trash folder: " + ec.message();
        return false;
    }
    fs::path target = trash / p.filename();
    for (int n = 2; fs::exists(fs::symlink_status(target, ec)); ++n) {
        target = trash / (p.stem().string() + " (" + std::to_string(n) + ")" +
                          p.extension().string());
    }
    fs::rename(p, target, ec);
    if (ec) {
        why = std::string(api::kAgentPolicy) + ": could not move " + p.string() +
              " to the trash (" + ec.message() + "); it was left where it is";
        return false;
    }
    moved_to = target.string();
    return true;
}

bool agent_file_act_overwrites(const std::string& id, const std::string& argument) {
    if (id == "mix.bounce" || id == "mix.stems") return false;
    if (id != "app.save_as" && id != "app.save_copy_in") return true;
    if (argument.empty() || !fs::path(argument).is_absolute()) return true;
    std::error_code ec;
    const fs::file_status st = fs::symlink_status(argument, ec);
    if (ec && st.type() != fs::file_type::not_found) return true;
    return fs::exists(st);
}

}  // namespace sonora
