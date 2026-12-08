// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/media_folder_disk.h"

#include <filesystem>
#include <fstream>
#include <iterator>

#include "sonora/api/unused_media.h"
#include "sonora/model/session_file.h"
#include "sonora/platform/file.h"
#include "sonora/session.h"
#include "sonora/tune_render.h"
#include "sonora/wav_reader.h"

namespace sonora {

namespace fs = std::filesystem;

namespace {

bool ends_with(const std::string& s, const std::string& tail) {
    return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

std::string relative_to_base(const fs::path& base, const fs::path& p) {
    return p.lexically_relative(base).generic_string();
}

}  // namespace

bool DiskMediaFolder::media_files(std::vector<MediaFile>& out, ListFailure& failed) {
    const fs::path base(folder_);
    for (const char* sub : {kMediaAudioDir, kMediaRenderedDir}) {
        const fs::path dir = base / sub;
        std::error_code ec;
        const fs::file_status top = fs::symlink_status(dir, ec);
        // A symlinked media folder holds files of somewhere else: none is
        // the session's to move.
        if (ec || !fs::is_directory(top)) continue;
        for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code type;
            const fs::file_status s = it->symlink_status(type);
            if (type || fs::is_directory(s)) continue;
            MediaFile f;
            f.path = relative_to_base(base, it->path());
            f.plain = fs::is_regular_file(s);
            platform::PathStatus st;
            if (f.plain && platform::path_status(it->path().string(), st)) {
                f.bytes = st.size;
                f.modified_ns = st.modified_ns;
            } else {
                f.plain = false;
            }
            out.push_back(std::move(f));
        }
        if (ec) {
            failed.path = sub;
            failed.why = "cannot list " + dir.string() + ": " + ec.message();
            return false;
        }
    }
    return true;
}

bool DiskMediaFolder::session_files(std::vector<std::string>& out, ListFailure& failed) {
    const fs::path base(folder_);
    std::error_code ec;
    fs::recursive_directory_iterator it(base, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code type;
        const fs::file_status s = it->symlink_status(type);
        if (type) continue;
        if (it.depth() == 0 && fs::is_directory(s) && it->path().filename() == kSessionTrashDir) {
            it.disable_recursion_pending();
            continue;
        }
        if (fs::is_directory(s)) continue;
        if (!ends_with(it->path().filename().string(), ".sonora")) continue;
        // A symlinked session file is read too: when in doubt, a reader.
        out.push_back(relative_to_base(base, it->path()));
    }
    if (ec) {
        failed.path = ".";
        failed.why = "cannot list the session folder " + folder_ + ": " + ec.message();
        return false;
    }
    return true;
}

bool DiskMediaFolder::media_paths(const std::string& path, std::vector<std::string>& out,
                                  std::string& why) {
    std::ifstream in(fs::path(folder_) / path, std::ios::binary);
    if (!in) {
        why = "cannot read " + path;
        return false;
    }
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) {
        why = "cannot read " + path;
        return false;
    }
    model::Loaded loaded;
    model::LoadError error;
    if (!model::deserialize(bytes, loaded, error)) {
        why = path + " does not open: " + error.text();
        return false;
    }
    document_media_paths(loaded.snapshot, out);
    return true;
}

bool DiskMediaFolder::is_take(const std::string& path) {
    WavReader file;
    std::string error;
    if (!file.open((fs::path(folder_) / path).string(), error)) return false;
    TakeDescription said;
    return parse_take_description(file.description(), said);
}

bool DiskMediaFolder::original_of(const std::string& sidecar, std::string& original,
                                  std::string& why) {
    std::ifstream in(fs::path(folder_) / sidecar, std::ios::binary);
    if (!in) {
        why = "cannot read " + sidecar;
        return false;
    }
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) {
        why = "cannot read " + sidecar;
        return false;
    }
    if (!tune_sidecar_original(text, original, why)) {
        why = sidecar + " does not parse, so the take it names is unknown: " + why;
        return false;
    }
    return true;
}

bool plain_media_file(const std::string& folder, const std::string& path, std::string& why) {
    if (!api::is_session_relative_path(path)) {
        why = "\"" + path + "\" is not a path inside the session folder";
        return false;
    }
    const std::string audio = std::string(kMediaAudioDir) + "/";
    const std::string rendered = std::string(kMediaRenderedDir) + "/";
    if (path.compare(0, audio.size(), audio) != 0 && path.compare(0, rendered.size(), rendered) != 0) {
        why = path + " is not in Audio Files or Rendered";
        return false;
    }
    fs::path at(folder);
    const fs::path rel(path);
    std::size_t left = static_cast<std::size_t>(std::distance(rel.begin(), rel.end()));
    for (const fs::path& part : rel) {
        at /= part;
        std::error_code ec;
        const fs::file_status s = fs::symlink_status(at, ec);
        if (ec) {
            why = "cannot read " + at.string() + ": " + ec.message();
            return false;
        }
        const bool last = --left == 0;
        if (fs::is_symlink(s)) {
            why = at.string() + " is a symlink";
            return false;
        }
        if (last ? !fs::is_regular_file(s) : !fs::is_directory(s)) {
            why = at.string() + (last ? " is not a regular file" : " is not a folder");
            return false;
        }
    }
    return true;
}

}  // namespace sonora
