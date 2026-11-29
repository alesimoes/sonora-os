// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shared tone library as a window shows it (docs/user/tone-library.md;
// the store is ampcab's shared_library.h): amp captures (.nam) and cabinet
// responses (.wav) the operator imported, outside every session. This is
// the Qt-free half of the Library tab's "Imported captures and responses"
// section: what Import and a drop do with several files and folders, the
// rows a list with a search box shows, rename, remove with the in-use
// warning, and re-linking a file this machine lost by its sha256.
//
// Every refusal is the store's own text (the cause and the next step), per
// file: one bad file never hides the others. Control-thread code: file I/O.
#pragma once

#include <set>
#include <string>
#include <vector>

#include "sonora/ampcab/shared_library.h"
#include "sonora/model/model.h"

namespace sonora::ui_tone_match {

struct ShelfRow {
    std::string sha256;
    std::string kind;     // "nam" or "ir"
    std::string name;
    std::string detail;   // "nam 0.5.4 WaveNet, 48 kHz" / "wav pcm 24-bit, 48 kHz, mono, 0.20 s"
    std::string licence;  // "Own recording", "Licence unknown", ...
    std::string origin;
    bool present = true;  // false: listed, FILE MISSING, re-link offered
    bool in_use = false;  // an insert of the open session names it
};

struct ShelfImportLine {
    std::string file;  // the file's own name
    bool ok = false;
    bool already_there = false;
    std::string text;  // what happened; a refusal's cause and next step
};

struct ShelfImportReport {
    std::vector<ShelfImportLine> lines;
    int imported = 0, already_there = 0, refused = 0;
    std::string summary;  // "2 imported, 1 already in the library, 1 refused."
};

enum class ShelfRemove { Removed, NeedsConfirm, Refused };

// What the licence field shows; an unknown licence is said, never guessed.
std::string shelf_licence_label(ampcab::LibraryLicence licence, const std::string& text);

// The sha256 of every file an insert of the session names (its Plugin
// Files): what "in use" means for a library item.
std::set<std::string> plugin_files_named(const model::Snapshot& document);

class SharedShelf {
public:
    // `root` empty: ampcab's default_library_root().
    explicit SharedShelf(std::string root = {});
    // False when no folder could be named (no HOME): every action says so.
    bool available() const { return !lib_.root().empty(); }
    const std::string& root() const { return lib_.root(); }

    // Files and folders, as chosen or dropped; a folder is searched for
    // .nam and .wav. `info.name` is ignored for more than one file: each
    // keeps its own name.
    ShelfImportReport import_paths(const std::vector<std::string>& paths, ampcab::ImportInfo info) const;

    // By name; `query` filters (case-insensitive).
    std::vector<ShelfRow> rows(ampcab::LibraryKind kind, const std::string& query,
                               const std::set<std::string>& in_use) const;

    bool rename(const std::string& sha256, const std::string& name, std::string& why) const;
    // An item in use is removed only when `confirmed`; otherwise `text` is
    // the question to put to the operator. `text` is the refusal otherwise.
    ShelfRemove remove(const std::string& sha256, const std::set<std::string>& in_use, bool confirmed,
                       std::string& text) const;
    // The library's own copy of an item, for a plugin's file slot. False with
    // `why` when the item is not listed or its file is gone.
    bool file_of(const std::string& sha256, std::string& path, std::string& name, std::string& why) const;

    // The operator points at a file for an item this machine lost: taken
    // only when its bytes are that item's.
    ShelfImportLine relink(const std::string& sha256, const std::string& path) const;

private:
    ampcab::SharedLibrary lib_;
};

}  // namespace sonora::ui_tone_match
