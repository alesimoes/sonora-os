// SPDX-License-Identifier: GPL-3.0-or-later
#include "ptx_media.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "sonora/audio_import.h"

namespace sonora::interchange {

namespace fs = std::filesystem;

std::string locate_ptx_source(const PtxAudioSource& s, const std::string& session_dir) {
    std::error_code ec;
    const fs::path stored(s.path);
    const fs::path name = stored.filename();
    const fs::path tries[] = {stored, fs::path(session_dir) / stored,
                              fs::path(session_dir) / "Audio Files" / name};
    for (const auto& t : tries)
        if (fs::is_regular_file(t, ec)) return t.string();
    if (name.empty() || session_dir.empty()) return {};
    // Sessions are moved and files filed in subfolders: look by name anywhere
    // under the session folder before calling a file missing.
    fs::recursive_directory_iterator it(session_dir, fs::directory_options::skip_permission_denied, ec),
        end;
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->path().filename() == name && it->is_regular_file(e2)) return it->path().string();
    }
    return {};
}

std::vector<std::string> missing_ptx_media(const PtxDocument& doc, const std::string& session_dir) {
    std::vector<std::string> out;
    for (const PtxAudioSource& s : doc.sources) {
        if (!locate_ptx_source(s, session_dir).empty()) continue;
        std::string n = fs::path(s.path).filename().string();
        if (n.empty()) n = s.path;
        if (std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
    }
    return out;
}

bool copy_ptx_media(PtxDocument& doc, const std::string& session_dir, const std::string& dest_dir,
                    ConversionReport& report, std::string& error) {
    std::error_code ec;
    fs::create_directories(dest_dir, ec);
    if (ec) {
        error = "ptx: cannot create '" + dest_dir + "': " + ec.message();
        return false;
    }
    // Pro Tools skips a missing file and opens the rest; so do we, and say so.
    std::vector<PtxAudioSource> kept;
    std::vector<std::int64_t> remap(doc.sources.size(), -1);
    std::vector<std::size_t> missing;
    for (std::size_t i = 0; i < doc.sources.size(); ++i) {
        PtxAudioSource& s = doc.sources[i];
        const fs::path name = fs::path(s.path).filename();
        const fs::path found = locate_ptx_source(s, session_dir);
        if (found.empty()) {
            missing.push_back(i);
            continue;
        }
        AudioInfo info;
        std::string why;
        if (!probe_audio(found.string(), info, why)) {
            error = "ptx: audio file '" + found.string() + "': " + why;
            return false;
        }
        const fs::path dest = fs::path(dest_dir) / name;
        fs::copy_file(found, dest, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            error = "ptx: cannot copy '" + found.string() + "': " + ec.message();
            return false;
        }
        s.path = dest.string();
        remap[i] = static_cast<std::int64_t>(kept.size());
        kept.push_back(s);
    }
    std::vector<std::size_t> clips(doc.sources.size(), 0);
    for (auto& t : doc.tracks) {
        std::vector<PtxRegion> live;
        for (PtxRegion r : t.regions) {
            if (r.source_index >= remap.size()) {  // left for the mapper to reject
                live.push_back(r);
                continue;
            }
            const bool stereo = r.right_source_index >= 0 &&
                                static_cast<std::size_t>(r.right_source_index) < remap.size();
            const std::int64_t right = stereo ? remap[static_cast<std::size_t>(r.right_source_index)] : 0;
            if (remap[r.source_index] < 0) {
                ++clips[r.source_index];
            } else if (stereo && right < 0) {
                ++clips[static_cast<std::size_t>(r.right_source_index)];
            } else {
                r.source_index = static_cast<std::uint32_t>(remap[r.source_index]);
                if (stereo) r.right_source_index = right;
                live.push_back(r);
            }
        }
        t.regions = std::move(live);
    }
    for (std::size_t i : missing) {
        const PtxAudioSource& s = doc.sources[i];
        const std::string& label = s.name.empty() || fs::path(s.path).filename().empty()
                                       ? s.path
                                       : fs::path(s.path).filename().string();
        report.dropped.push_back("Missing audio: " + label + " (" + std::to_string(clips[i]) +
                                 (clips[i] == 1 ? " clip" : " clips") + " skipped)");
    }
    doc.sources = std::move(kept);
    return true;
}

}  // namespace sonora::interchange
