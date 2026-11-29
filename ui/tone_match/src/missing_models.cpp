// SPDX-License-Identifier: GPL-3.0-or-later
// What a session names and does not hold, found again by sha256 (missing_models.h).
#include "sonora/ui_tone_match/missing_models.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "sonora/sha256.h"

namespace sonora::ui_tone_match {

namespace {

namespace fs = std::filesystem;

std::string base_name(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string extension(const std::string& file) {
    const std::size_t dot = file.find_last_of('.');
    std::string ext = dot == std::string::npos ? std::string() : file.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
    return ext;
}

bool hash_file(const fs::path& p, std::string& out) {
    std::FILE* in = std::fopen(p.string().c_str(), "rb");
    if (in == nullptr) return false;
    Sha256 h;
    std::vector<char> buffer(std::size_t{1} << 20);
    std::size_t got = 0;
    while ((got = std::fread(buffer.data(), 1, buffer.size(), in)) > 0) h.update(buffer.data(), got);
    const bool ok = !std::ferror(in);
    std::fclose(in);
    if (ok) out = h.hex();
    return ok;
}

// Empty when the session holds the file as named.
std::string problem_of(const std::string& folder, const model::PluginFileRef& f) {
    // A received session is untrusted: a path that leaves the folder is not followed.
    if (f.path.empty() || f.path.front() == '/' || f.path.find("..") != std::string::npos) return "missing";
    const fs::path at = fs::path(folder) / f.path;
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(at, ec))) return "missing";
    std::string sha;
    if (fs::file_size(at, ec) != f.bytes || ec || !hash_file(at, sha) || sha != f.sha256) return "changed on disk";
    return {};
}

struct Owner {
    std::string track, plugin;
};

Owner owner_of(const model::Snapshot& doc, model::Id insert) {
    if (!doc.edit) return {};
    for (const auto& track : doc.edit->tracks) {
        if (!track) continue;
        for (const model::Insert& i : track->inserts)
            if (i.id == insert) return {track->name, i.plugin.name};
    }
    for (const model::Bus& bus : doc.edit->buses)
        for (const model::Insert& i : bus.inserts)
            if (i.id == insert) return {bus.name, i.plugin.name};
    return {};
}

}  // namespace

std::vector<MissingModel> find_missing_models(const std::string& folder, const model::Snapshot& document,
                                              const SharedShelf& shelf) {
    std::vector<MissingModel> out;
    if (folder.empty()) return out;
    for (const model::InsertMix& mix : document.mix.inserts) {
        if (!mix.state) continue;
        for (const model::PluginFileRef& f : mix.state->files) {
            const std::string file = base_name(f.path);
            const std::string ext = extension(file);
            if (ext != "nam" && ext != "wav") continue;
            const std::string problem = problem_of(folder, f);
            if (problem.empty()) continue;
            MissingModel m;
            m.insert = mix.insert;
            const Owner o = owner_of(document, mix.insert);
            m.track = o.track;
            m.plugin = o.plugin;
            m.path = f.path;
            m.file = file;
            m.sha256 = f.sha256;
            m.kind = ext == "nam" ? "nam" : "ir";
            m.problem = problem;
            std::string path, why;
            m.in_library = shelf.file_of(f.sha256, path, m.library_name, why);
            out.push_back(std::move(m));
        }
    }
    return out;
}

RelinkAnswer relink_from_library(const MissingModel& m, const SharedShelf& shelf) {
    RelinkAnswer a;
    std::string name;
    a.ok = shelf.file_of(m.sha256, a.path, name, a.text);
    if (a.ok) a.text = "\"" + name + "\" from the tone library.";
    return a;
}

RelinkAnswer relink_from_file(const MissingModel& m, const std::string& chosen, const SharedShelf& shelf,
                              bool import) {
    RelinkAnswer a;
    std::string sha;
    std::error_code ec;
    if (!fs::is_regular_file(chosen, ec) || !hash_file(chosen, sha)) {
        a.text = base_name(chosen) + " cannot be read. Choose the file the session used.";
        return a;
    }
    if (sha != m.sha256) {
        a.text = base_name(chosen) + " is not the file this session used (its content differs). Choose the same " +
                 (m.kind == "nam" ? "capture" : "response") +
                 ", or pick another one in the insert's panel instead.";
        return a;
    }
    a.ok = true;
    a.path = fs::absolute(chosen, ec).string();
    a.text = base_name(chosen) + " is the file this session used.";
    if (!import) return a;
    ampcab::ImportInfo info;
    const ShelfImportReport report = shelf.import_paths({chosen}, info);
    std::string path, name, why;
    if (shelf.file_of(m.sha256, path, name, why)) {
        a.path = path;
        a.text += " It is in the tone library now.";
    } else {
        // The session is repaired either way; the library says why it did not take it.
        a.text += " The library did not take it: " +
                  (report.lines.empty() ? why : report.lines.front().text);
    }
    return a;
}

std::string slot_for(const MissingModel& m, const std::vector<PickerSlot>& slots) {
    for (const PickerSlot& s : slots)
        if (!s.path.empty() && base_name(s.path) == m.file) return s.id;
    const std::string ext = m.kind == "nam" ? "nam" : "wav";
    for (const PickerSlot& s : slots)
        if (s.extensions.empty() || std::find(s.extensions.begin(), s.extensions.end(), ext) != s.extensions.end())
            return s.id;
    return {};
}

}  // namespace sonora::ui_tone_match
