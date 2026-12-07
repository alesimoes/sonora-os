// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/media_references.h"

#include <algorithm>

namespace sonora {

namespace {

// `path` relative to `folder` when it is an absolute path inside it;
// otherwise as it is.
std::string relative_to(const std::string& folder, const std::string& path) {
    if (path.empty() || path.front() != '/' || folder.empty()) return path;
    const std::string base = media_key(folder);
    const std::string key = media_key(path);
    if (key.size() > base.size() + 1 && key.compare(0, base.size(), base) == 0 &&
        key[base.size()] == '/') {
        return key.substr(base.size() + 1);
    }
    return path;
}

}  // namespace

std::string media_key(std::string_view path) {
    std::vector<std::string> parts;
    std::size_t at = 0;
    const bool absolute = !path.empty() && (path.front() == '/' || path.front() == '\\');
    while (at <= path.size()) {
        std::size_t end = path.find_first_of("/\\", at);
        if (end == std::string_view::npos) end = path.size();
        std::string part(path.substr(at, end - at));
        at = end + 1;
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            if (!parts.empty()) parts.pop_back();
            continue;
        }
        for (char& c : part) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        parts.push_back(std::move(part));
    }
    std::string out = absolute ? "/" : "";
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i != 0) out += '/';
        out += parts[i];
    }
    return out;
}

bool ReferenceSet::uses(std::string_view path) const { return keys.count(media_key(path)) != 0; }

void document_media_paths(const model::Snapshot& document, std::vector<std::string>& out) {
    if (document.sources) {
        for (const model::Source& s : document.sources->sources) out.push_back(s.path);
        for (const model::MidiSource& s : document.sources->midi_sources) out.push_back(s.path);
    }
    out.insert(out.end(), document.settings.left_takes.begin(), document.settings.left_takes.end());
}

ReferenceSet build_reference_set(const std::string& folder, const std::vector<std::string>& named,
                                 FolderLister& lister, SessionFileParser& parser) {
    ReferenceSet set;
    for (const std::string& p : named) set.keys.insert(media_key(relative_to(folder, p)));
    std::vector<std::string> files;
    ListFailure failed;
    if (!lister.session_files(files, failed)) {
        set.refused = true;
        set.refused_file = failed.path;
        set.why = failed.why;
        return set;
    }
    std::string why;
    std::sort(files.begin(), files.end());
    for (const std::string& f : files) {
        std::vector<std::string> paths;
        if (!parser.media_paths(f, paths, why)) {
            set.refused = true;
            set.refused_file = f;
            set.why = why;
            return set;
        }
        for (const std::string& p : paths) set.keys.insert(media_key(relative_to(folder, p)));
    }
    return set;
}

}  // namespace sonora
