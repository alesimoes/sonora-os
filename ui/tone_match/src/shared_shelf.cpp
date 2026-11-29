// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/shared_shelf.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <system_error>

namespace sonora::ui_tone_match {

namespace fs = std::filesystem;

namespace {

constexpr const char* kNoFolder =
    "There is no library folder on this machine: neither HOME nor XDG_DATA_HOME is set. Set "
    "SONORA_TONE_LIBRARY_DIR to a folder you can write to and try again.";

std::string file_name(const std::string& path) { return fs::path(path).filename().string(); }

std::string rate_text(double hz) {
    char b[32];
    if (hz >= 1000.0 && hz == static_cast<double>(static_cast<long>(hz / 100.0)) * 100.0)
        std::snprintf(b, sizeof b, "%g kHz", hz / 1000.0);
    else
        std::snprintf(b, sizeof b, "%.0f Hz", hz);
    return b;
}

std::string detail_of(const ampcab::LibraryEntry& e) {
    std::string d = e.format;
    if (e.sample_rate > 0.0) d += (d.empty() ? "" : ", ") + rate_text(e.sample_rate);
    if (e.kind == ampcab::LibraryKind::Ir && e.channels > 0) {
        char b[48];
        std::snprintf(b, sizeof b, ", %s, %.2f s", e.channels == 1 ? "mono" : e.channels == 2 ? "stereo" : "multichannel",
                      e.seconds);
        d += b;
    }
    return d;
}

ShelfImportLine line_of(const std::string& file, const ampcab::ImportResult& r) {
    ShelfImportLine l;
    l.file = file;
    l.ok = r.ok;
    l.already_there = r.ok && r.already_there;
    if (!r.ok)
        l.text = r.message.empty() ? std::string("Not imported.") : r.message;
    else if (r.already_there)
        l.text = "Already in the library as \"" + r.entry.name + "\"; nothing was copied.";
    else
        l.text = "Imported as \"" + r.entry.name + "\"." + (r.message.empty() ? "" : " " + r.message);
    return l;
}

// Every .nam and .wav under `dir`, by path, so two imports list alike.
std::vector<std::string> tone_files_under(const std::string& dir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        std::string ext = it->path().extension().string();
        for (char& c : ext) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        if (ext == ".nam" || ext == ".wav") out.push_back(it->path().string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

void count(ShelfImportReport& rep, ShelfImportLine line) {
    if (!line.ok) ++rep.refused;
    else if (line.already_there) ++rep.already_there;
    else ++rep.imported;
    rep.lines.push_back(std::move(line));
}

std::string summary_of(const ShelfImportReport& r) {
    if (r.lines.empty()) return "Nothing to import: no .nam or .wav file was given or found.";
    std::string s = std::to_string(r.imported) + " imported";
    if (r.already_there > 0) s += ", " + std::to_string(r.already_there) + " already in the library";
    if (r.refused > 0) s += ", " + std::to_string(r.refused) + " refused (each says why below)";
    return s + ".";
}

}  // namespace

std::string shelf_licence_label(ampcab::LibraryLicence licence, const std::string& text) {
    std::string base;
    switch (licence) {
    case ampcab::LibraryLicence::Own: base = "Own recording"; break;
    case ampcab::LibraryLicence::CreativeCommons: base = "Creative Commons"; break;
    case ampcab::LibraryLicence::Mit: base = "MIT"; break;
    case ampcab::LibraryLicence::Other: base = "Other licence"; break;
    case ampcab::LibraryLicence::Unknown: base = "Licence unknown"; break;
    }
    return text.empty() ? base : base + ": " + text;
}

std::set<std::string> plugin_files_named(const model::Snapshot& document) {
    std::set<std::string> out;
    for (const model::InsertMix& m : document.mix.inserts) {
        if (!m.state) continue;
        for (const auto& f : m.state->files) out.insert(f.sha256);
    }
    return out;
}

SharedShelf::SharedShelf(std::string root) : lib_(root.empty() ? ampcab::default_library_root() : std::move(root)) {}

ShelfImportReport SharedShelf::import_paths(const std::vector<std::string>& paths, ampcab::ImportInfo info) const {
    ShelfImportReport rep;
    if (!available()) {
        rep.refused = 1;
        rep.lines.push_back({std::string(), false, false, kNoFolder});
        rep.summary = kNoFolder;
        return rep;
    }
    // One name cannot be several files': each then keeps its own.
    std::error_code ec;
    if (paths.size() != 1 || fs::is_directory(paths.front(), ec)) info.name.clear();
    for (const std::string& p : paths) {
        if (!fs::is_directory(p, ec)) {
            count(rep, line_of(file_name(p), lib_.import_file(p, info)));
            continue;
        }
        // File by file, so a refusal names the file it is about.
        const std::vector<std::string> files = tone_files_under(p);
        if (files.empty())
            count(rep, {file_name(p), false, false, "No .nam or .wav file in this folder."});
        for (const std::string& f : files) count(rep, line_of(file_name(f), lib_.import_file(f, info)));
    }
    rep.summary = summary_of(rep);
    return rep;
}

std::vector<ShelfRow> SharedShelf::rows(ampcab::LibraryKind kind, const std::string& query,
                                        const std::set<std::string>& in_use) const {
    std::vector<ShelfRow> out;
    if (!available()) return out;
    for (const ampcab::LibraryEntry& e : lib_.list(kind, query)) {
        ShelfRow r;
        r.sha256 = e.sha256;
        r.kind = kind == ampcab::LibraryKind::Nam ? "nam" : "ir";
        r.name = e.name;
        r.detail = e.present ? detail_of(e) : std::string("FILE MISSING: re-link it or import the same file again");
        r.licence = shelf_licence_label(e.licence, e.licence_text);
        r.origin = e.origin;
        r.present = e.present;
        r.in_use = in_use.count(e.sha256) != 0;
        out.push_back(std::move(r));
    }
    return out;
}

bool SharedShelf::file_of(const std::string& sha256, std::string& path, std::string& name,
                          std::string& why) const {
    if (!available()) return why = kNoFolder, false;
    ampcab::LibraryEntry e;
    if (!lib_.find(sha256, e)) return why = "This item is not in the library any more.", false;
    name = e.name;
    if (!e.present)
        return why = "\"" + e.name + "\" is listed but its file is missing. Re-link it in Tone Match, Library tab.",
               false;
    path = e.path;
    return true;
}

bool SharedShelf::rename(const std::string& sha256, const std::string& name, std::string& why) const {
    if (!available()) return why = kNoFolder, false;
    return lib_.rename(sha256, name, why);
}

ShelfRemove SharedShelf::remove(const std::string& sha256, const std::set<std::string>& in_use, bool confirmed,
                                std::string& text) const {
    if (!available()) return text = kNoFolder, ShelfRemove::Refused;
    if (in_use.count(sha256) != 0 && !confirmed) {
        ampcab::LibraryEntry e;
        const std::string name = lib_.find(sha256, e) ? e.name : sha256.substr(0, 8);
        text = "\"" + name + "\" is used by an insert of this session. The session keeps its own copy under Plugin "
               "Files, so it still plays here; other sessions that use it will ask for the file. Remove it from the "
               "library anyway?";
        return ShelfRemove::NeedsConfirm;
    }
    return lib_.remove(sha256, in_use, confirmed, text) ? ShelfRemove::Removed : ShelfRemove::Refused;
}

ShelfImportLine SharedShelf::relink(const std::string& sha256, const std::string& path) const {
    if (!available()) return {file_name(path), false, false, kNoFolder};
    ampcab::LibraryEntry e;
    ampcab::ImportInfo info;
    if (lib_.find(sha256, e)) {
        // The card survived the file: what the operator said about it stays.
        info.name = e.name;
        info.licence = e.licence;
        info.licence_text = e.licence_text;
        info.origin = e.origin;
    }
    ShelfImportLine l = line_of(file_name(path), lib_.relink(sha256, path, info));
    if (l.ok) l.text = "Re-linked: \"" + (info.name.empty() ? l.file : info.name) + "\" is back in the library.";
    return l;
}

}  // namespace sonora::ui_tone_match
