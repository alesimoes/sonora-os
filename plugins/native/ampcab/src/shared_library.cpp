// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shared tone library's files (shared_library.h): import with the bytes
// hashed, the card beside each file, the list, rename, remove and relink.
// The checks of a file's content are in shared_library_check.cpp.
#include "sonora/ampcab/shared_library.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

#include "sonora/json/json.h"
#include "sonora/sha256.h"

namespace sonora::ampcab {

namespace fs = std::filesystem;

namespace {

constexpr const char* kCardSchema = "sonora.tone_library.card/1";

const char* dir_of(LibraryKind k) { return k == LibraryKind::Nam ? "nam" : "ir"; }
const char* ext_of(LibraryKind k) { return k == LibraryKind::Nam ? ".nam" : ".wav"; }

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool kind_of(const fs::path& p, LibraryKind& out) {
    const std::string e = lower(p.extension().string());
    if (e == ".nam") out = LibraryKind::Nam;
    else if (e == ".wav") out = LibraryKind::Ir;
    else return false;
    return true;
}

bool read_bytes(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return !f.bad();
}

// Temporary name, then rename: nothing or the whole file.
bool write_bytes(const fs::path& p, const std::string& bytes) {
    fs::path tmp = p;
    tmp += ".partial";
    std::error_code ec;
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        f.flush();
        if (!f) {
            f.close();
            fs::remove(tmp, ec);
            return false;
        }
    }
    fs::rename(tmp, p, ec);
    if (ec) fs::remove(tmp, ec);
    return !ec;
}

std::string clean_text(std::string s, std::size_t max) {
    std::string out;
    for (const char c : s)
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f) out.push_back(c);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    if (!json::valid_utf8(out)) return {};
    if (out.size() > max) {
        out.resize(max);
        while (!out.empty() && !json::valid_utf8(out)) out.pop_back();  // never half a character
    }
    return out;
}

bool valid_name(const std::string& name, std::string& why) {
    if (name.empty() || name.size() > kLibraryNameMax || clean_text(name, kLibraryNameMax) != name) {
        why = "A name is 1 to " + std::to_string(kLibraryNameMax) + " characters, with no control characters.";
        return false;
    }
    return true;
}

std::string number(double v) {
    char b[40];
    std::snprintf(b, sizeof b, "%.6g", v);
    return b;
}

std::string card_text(const LibraryEntry& e) {
    json::Value c = json::Value::object();
    c.set("schema", json::Value::string(kCardSchema));
    c.set("kind", json::Value::string(dir_of(e.kind)));
    c.set("sha256", json::Value::string(e.sha256));
    c.set("name", json::Value::string(e.name));
    c.set("bytes", json::Value::integer(static_cast<std::int64_t>(e.bytes)));
    c.set("licence", json::Value::string(licence_id(e.licence)));
    c.set("licence_text", json::Value::string(e.licence_text));
    c.set("origin", json::Value::string(e.origin));
    c.set("format", json::Value::string(e.format));
    c.set("sample_rate", json::Value::number_lexeme(number(e.sample_rate)));
    c.set("channels", json::Value::integer(e.channels));
    c.set("seconds", json::Value::number_lexeme(number(e.seconds)));
    std::string out, error;
    return json::write(c, out, error) ? out : std::string();
}

std::string text_of(const json::Value& c, const char* key) {
    const json::Value* v = c.find(key);
    return v != nullptr && v->is_string() ? v->text() : std::string();
}

double number_of(const json::Value& c, const char* key) {
    const json::Value* v = c.find(key);
    double d = 0.0;
    return v != nullptr && v->to_double(d) ? d : 0.0;
}

bool is_sha(const std::string& s) {
    if (s.size() != 64) return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// A card that does not parse, or names another file, is not an entry.
bool read_card(const fs::path& card, LibraryKind kind, LibraryEntry& e) {
    std::string text;
    json::Value c;
    json::Error err;
    if (!read_bytes(card, text) || !json::parse(text, c, err) || !c.is_object()) return false;
    if (text_of(c, "schema") != kCardSchema || text_of(c, "kind") != dir_of(kind)) return false;
    e.kind = kind;
    e.sha256 = text_of(c, "sha256");
    if (!is_sha(e.sha256) || card.filename().string() != e.sha256 + ".card.json") return false;
    e.name = text_of(c, "name");
    e.bytes = static_cast<std::uint64_t>(number_of(c, "bytes"));
    if (!parse_licence(text_of(c, "licence"), e.licence)) e.licence = LibraryLicence::Unknown;
    e.licence_text = text_of(c, "licence_text");
    e.origin = text_of(c, "origin");
    e.format = text_of(c, "format");
    e.sample_rate = number_of(c, "sample_rate");
    e.channels = static_cast<std::uint32_t>(number_of(c, "channels"));
    e.seconds = number_of(c, "seconds");
    e.relative_path = std::string(dir_of(kind)) + "/" + e.sha256 + ext_of(kind);
    const fs::path file = card.parent_path() / (e.sha256 + ext_of(kind));
    e.path = file.string();
    std::error_code ec;
    e.present = fs::is_regular_file(file, ec) && fs::file_size(file, ec) == e.bytes;
    return true;
}

ImportResult refused(const std::string& message) {
    ImportResult r;
    r.message = message;
    return r;
}

}  // namespace

const char* licence_id(LibraryLicence l) noexcept {
    switch (l) {
    case LibraryLicence::Own: return "own";
    case LibraryLicence::CreativeCommons: return "cc";
    case LibraryLicence::Mit: return "mit";
    case LibraryLicence::Other: return "other";
    case LibraryLicence::Unknown: break;
    }
    return "unknown";
}

bool parse_licence(std::string_view id, LibraryLicence& out) noexcept {
    for (const LibraryLicence l : {LibraryLicence::Own, LibraryLicence::CreativeCommons, LibraryLicence::Mit,
                                   LibraryLicence::Other, LibraryLicence::Unknown}) {
        if (id == licence_id(l)) {
            out = l;
            return true;
        }
    }
    return false;
}

std::string default_library_root() {
    const auto env = [](const char* name) {
        const char* v = std::getenv(name);
        return v != nullptr ? std::string(v) : std::string();
    };
    if (const std::string v = env("SONORA_TONE_LIBRARY_DIR"); !v.empty()) return v;
    if (const std::string v = env("XDG_DATA_HOME"); !v.empty() && v[0] == '/') return v + "/sonora/tonematch/library";
    if (const std::string v = env("HOME"); !v.empty() && v[0] == '/') return v + "/.local/share/sonora/tonematch/library";
    if (const std::string v = env("LOCALAPPDATA"); !v.empty())
        return (fs::path(v) / "sonora" / "tonematch" / "library").string();
    return {};
}

ImportResult SharedLibrary::import_file(const std::string& path, const ImportInfo& info) const {
    const fs::path src(path);
    const std::string shown = src.filename().string();
    if (root_.empty()) return refused("There is no library folder on this machine (set SONORA_TONE_LIBRARY_DIR).");
    LibraryKind kind;
    if (!kind_of(src, kind))
        return refused(shown + ": not imported. The library takes amp captures (.nam) and impulse responses (.wav).");
    std::error_code ec;
    const auto size = fs::file_size(src, ec);
    if (ec || !fs::is_regular_file(src, ec)) return refused(shown + ": cannot be read. Check that the file is still there.");
    if (size > kLibraryMaxFileBytes)
        return refused(shown + ": larger than 64 MB, which no capture or cabinet response is. Check that it is the right file.");
    std::string bytes;
    if (!read_bytes(src, bytes)) return refused(shown + ": cannot be read. Check that the file is still there.");

    LibraryEntry e;
    e.kind = kind;
    std::string why, notice;
    if (kind == LibraryKind::Nam) {
        if (!check_nam(bytes, &e.format, &e.sample_rate, &why)) return refused(shown + ": not imported. " + why);
    } else {
        if (!check_ir(bytes, &e.format, &e.sample_rate, &e.channels, &e.seconds, &why))
            return refused(shown + ": not imported. " + why);
        notice = why;  // what the cabinet will do with it (first channel, first second, its rate)
    }
    e.sha256 = sha256_hex(bytes);
    e.bytes = bytes.size();
    e.relative_path = std::string(dir_of(kind)) + "/" + e.sha256 + ext_of(kind);

    const fs::path dir = fs::path(root_) / dir_of(kind);
    const fs::path file = dir / (e.sha256 + ext_of(kind));
    const fs::path card = dir / (e.sha256 + ".card.json");
    e.path = file.string();
    ImportResult r;
    LibraryEntry had;
    if (fs::is_regular_file(file, ec) && read_card(card, kind, had) && had.present) {
        // The same bytes: nothing is written, and the name and licence the
        // operator gave the first time stay.
        r.ok = true;
        r.already_there = true;
        r.entry = had;
        r.message = shown + ": already in the library as \"" + had.name + "\".";
        return r;
    }
    e.name = clean_text(info.name.empty() ? src.stem().string() : info.name, kLibraryNameMax);
    if (e.name.empty()) e.name = (kind == LibraryKind::Nam ? "Capture " : "Response ") + e.sha256.substr(0, 8);
    e.licence = info.licence;
    e.licence_text = clean_text(info.licence_text, 200);
    e.origin = clean_text(info.origin, 400);
    fs::create_directories(dir, ec);
    const std::string card_bytes = card_text(e);
    if (ec || card_bytes.empty() || !write_bytes(file, bytes) || !write_bytes(card, card_bytes)) {
        fs::remove(file, ec);
        return refused(shown + ": cannot be written to the library folder " + dir.string() + ".");
    }
    r.ok = true;
    r.entry = e;
    r.message = notice;
    return r;
}

std::vector<ImportResult> SharedLibrary::import_folder(const std::string& dir, const ImportInfo& info) const {
    std::vector<fs::path> files;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        LibraryKind k;
        if (it->is_regular_file(ec) && kind_of(it->path(), k)) files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    std::vector<ImportResult> out;
    if (files.empty()) {
        out.push_back(refused(dir + ": no .nam or .wav file in this folder."));
        return out;
    }
    ImportInfo each = info;
    each.name.clear();  // one name cannot be every file's
    for (const fs::path& f : files) out.push_back(import_file(f.string(), each));
    return out;
}

std::vector<LibraryEntry> SharedLibrary::list(LibraryKind kind, const std::string& query) const {
    std::vector<LibraryEntry> out;
    if (root_.empty()) return out;
    const std::string q = lower(query);
    std::error_code ec;
    for (fs::directory_iterator it(fs::path(root_) / dir_of(kind), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        const std::string tail = ".card.json";
        if (name.size() <= tail.size() || name.compare(name.size() - tail.size(), tail.size(), tail) != 0) continue;
        LibraryEntry e;
        if (!read_card(it->path(), kind, e)) continue;
        if (!q.empty() && lower(e.name).find(q) == std::string::npos) continue;
        out.push_back(std::move(e));
    }
    std::sort(out.begin(), out.end(), [](const LibraryEntry& a, const LibraryEntry& b) {
        const std::string x = lower(a.name), y = lower(b.name);
        return x != y ? x < y : a.sha256 < b.sha256;
    });
    return out;
}

bool SharedLibrary::find(const std::string& sha256, LibraryEntry& out) const {
    if (root_.empty() || !is_sha(sha256)) return false;
    for (const LibraryKind k : {LibraryKind::Nam, LibraryKind::Ir})
        if (read_card(fs::path(root_) / dir_of(k) / (sha256 + ".card.json"), k, out)) return true;
    return false;
}

bool SharedLibrary::rename(const std::string& sha256, const std::string& name, std::string& why) const {
    LibraryEntry e;
    if (!find(sha256, e)) {
        why = "That item is not in the library.";
        return false;
    }
    if (!valid_name(name, why)) return false;
    e.name = name;
    const fs::path card = fs::path(e.path).parent_path() / (e.sha256 + ".card.json");
    if (!write_bytes(card, card_text(e))) {
        why = "The item's card cannot be written.";
        return false;
    }
    return true;
}

bool SharedLibrary::remove(const std::string& sha256, const std::set<std::string>& in_use, bool even_if_in_use,
                           std::string& why) const {
    LibraryEntry e;
    if (!find(sha256, e)) {
        why = "That item is not in the library.";
        return false;
    }
    if (in_use.count(sha256) != 0 && !even_if_in_use) {
        why = "\"" + e.name + "\" is used by a plug-in of the open session. Removing it leaves that plug-in without "
              "its file the next time the session opens, unless the session has its own copy.";
        return false;
    }
    std::error_code ec;
    const fs::path card = fs::path(e.path).parent_path() / (e.sha256 + ".card.json");
    fs::remove(e.path, ec);
    if (ec) {
        why = "The file cannot be removed: " + e.path;
        return false;
    }
    fs::remove(card, ec);
    return true;
}

ImportResult SharedLibrary::relink(const std::string& sha256, const std::string& path, const ImportInfo& info) const {
    std::string bytes;
    const std::string shown = fs::path(path).filename().string();
    if (!is_sha(sha256)) return refused("The session does not name a library item.");
    if (!read_bytes(path, bytes)) return refused(shown + ": cannot be read. Check that the file is still there.");
    if (sha256_hex(bytes) != sha256)
        return refused(shown + ": this is not the file the session used (its content differs). Choose the same "
                               "file, or pick another item for the plug-in.");
    return import_file(path, info);
}

}  // namespace sonora::ampcab
