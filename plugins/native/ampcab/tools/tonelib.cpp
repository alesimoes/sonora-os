// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-tonelib: the shared tone library from a terminal (shared_library.h).
//
//   sonora-tonelib where
//   sonora-tonelib import [--name N] [--licence own|cc|mit|other|unknown]
//                         [--licence-text T] [--origin TEXT-OR-URL] PATH...
//   sonora-tonelib list [nam|ir] [--search TEXT]
//   sonora-tonelib rename SHA256 NAME
//   sonora-tonelib remove SHA256 --yes
//
// --library DIR before the command uses another folder. A PATH may be a file
// or a folder (every .nam and .wav under it). Exit 0 done, 1 something was
// refused (each refusal is printed with its cause and next step), 2 usage.
// Removing asks nothing here, so it wants --yes: this tool does not know
// which sessions use an item.
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "sonora/ampcab/shared_library.h"

namespace {

using namespace sonora::ampcab;

int usage() {
    std::fputs("usage: sonora-tonelib [--library DIR] where | import [--name N] [--licence own|cc|mit|other|unknown]"
               " [--licence-text T] [--origin O] PATH... | list [nam|ir] [--search TEXT] | rename SHA256 NAME |"
               " remove SHA256 --yes\n",
               stderr);
    return 2;
}

void print_entry(const LibraryEntry& e) {
    std::printf("%s  %-3s  %-28s  %s", e.sha256.substr(0, 12).c_str(), e.kind == LibraryKind::Nam ? "nam" : "ir",
                e.name.c_str(), e.format.c_str());
    if (e.sample_rate > 0.0) std::printf(", %.0f Hz", e.sample_rate);
    if (e.kind == LibraryKind::Ir) std::printf(", %.2f s", e.seconds);
    std::printf("  licence: %s%s%s%s\n", licence_id(e.licence), e.licence_text.empty() ? "" : " (",
                e.licence_text.c_str(), e.licence_text.empty() ? "" : ")");
    if (!e.present) std::printf("              FILE MISSING: import it again (same file) to bring it back\n");
}

// A full sha256, or a prefix that names exactly one entry.
bool resolve(const SharedLibrary& lib, const std::string& given, std::string& sha) {
    int found = 0;
    for (const LibraryKind k : {LibraryKind::Nam, LibraryKind::Ir})
        for (const LibraryEntry& e : lib.list(k))
            if (e.sha256.compare(0, given.size(), given) == 0) {
                sha = e.sha256;
                ++found;
            }
    if (found == 1) return true;
    std::fprintf(stderr, "sonora-tonelib: '%s' names %s\n", given.c_str(),
                 found == 0 ? "no item of the library" : "more than one item: give more of the sha256");
    return false;
}

int cmd_import(const SharedLibrary& lib, const std::vector<std::string>& a) {
    ImportInfo info;
    std::vector<std::string> paths;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const bool value = i + 1 < a.size();
        if (a[i] == "--name" && value) info.name = a[++i];
        else if (a[i] == "--licence" && value) {
            if (!parse_licence(a[++i], info.licence)) return usage();
        } else if (a[i] == "--licence-text" && value) info.licence_text = a[++i];
        else if (a[i] == "--origin" && value) info.origin = a[++i];
        else if (a[i].rfind("--", 0) == 0) return usage();
        else paths.push_back(a[i]);
    }
    if (paths.empty()) return usage();
    int refused = 0, added = 0, there = 0;
    for (const std::string& p : paths) {
        std::error_code ec;
        std::vector<ImportResult> results;
        if (std::filesystem::is_directory(p, ec)) results = lib.import_folder(p, info);
        else results.push_back(lib.import_file(p, info));
        for (const ImportResult& r : results) {
            if (!r.ok) {
                ++refused;
                std::fprintf(stderr, "refused: %s\n", r.message.c_str());
                continue;
            }
            r.already_there ? ++there : ++added;
            print_entry(r.entry);
            if (!r.message.empty()) std::printf("              %s\n", r.message.c_str());
        }
    }
    std::printf("%d imported, %d already there, %d refused. Library: %s\n", added, there, refused, lib.root().c_str());
    if (info.licence == LibraryLicence::Unknown && added > 0)
        std::puts("No licence was given (--licence): the items are marked unknown. Check each file's licence before "
                  "you publish work made with it.");
    return refused == 0 ? 0 : 1;
}

int cmd_list(const SharedLibrary& lib, const std::vector<std::string>& a) {
    bool nam = true, ir = true;
    std::string query;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i] == "nam") ir = false;
        else if (a[i] == "ir") nam = false;
        else if (a[i] == "--search" && i + 1 < a.size()) query = a[++i];
        else return usage();
    }
    std::size_t n = 0;
    for (const LibraryKind k : {LibraryKind::Nam, LibraryKind::Ir}) {
        if ((k == LibraryKind::Nam && !nam) || (k == LibraryKind::Ir && !ir)) continue;
        for (const LibraryEntry& e : lib.list(k, query)) {
            print_entry(e);
            ++n;
        }
    }
    if (n == 0) std::printf("Nothing %s in %s\n", query.empty() ? "imported yet" : "matches", lib.root().c_str());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    std::string root = default_library_root();
    if (args.size() >= 2 && args[0] == "--library") {
        root = args[1];
        args.erase(args.begin(), args.begin() + 2);
    }
    if (args.empty()) return usage();
    if (root.empty()) {
        std::fputs("sonora-tonelib: no library folder on this machine: set SONORA_TONE_LIBRARY_DIR or pass --library DIR\n",
                   stderr);
        return 1;
    }
    const SharedLibrary lib(root);
    const std::string cmd = args[0];
    args.erase(args.begin());
    if (cmd == "where" && args.empty()) {
        std::puts(root.c_str());
        return 0;
    }
    if (cmd == "import") return cmd_import(lib, args);
    if (cmd == "list") return cmd_list(lib, args);
    std::string sha, why;
    if (cmd == "rename" && args.size() == 2) {
        if (!resolve(lib, args[0], sha)) return 1;
        if (lib.rename(sha, args[1], why)) return 0;
        std::fprintf(stderr, "sonora-tonelib: %s\n", why.c_str());
        return 1;
    }
    if (cmd == "remove" && args.size() == 2 && args[1] == "--yes") {
        if (!resolve(lib, args[0], sha)) return 1;
        if (lib.remove(sha, {}, true, why)) return 0;
        std::fprintf(stderr, "sonora-tonelib: %s\n", why.c_str());
        return 1;
    }
    return usage();
}
