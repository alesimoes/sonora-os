// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shared tone library (owner, 2026-11-29): amp captures (`.nam`) and
// cabinet impulse responses (`.wav`) the operator brought from outside,
// imported once per user and machine and used from any session and any
// track. Outside every session, content-addressed like a Tone Match asset
// (ADR-0323 §2), one card beside each file:
//
//   <root>/nam/<sha256>.nam   <root>/nam/<sha256>.card.json
//   <root>/ir/<sha256>.wav    <root>/ir/<sha256>.card.json
//
// The same bytes are never stored twice: importing a file that is already
// there returns its entry. A track that uses an entry reads the library's
// one file; nothing is copied per track.
//
// Nothing here is ours to redistribute. The card records what the operator
// said about the file (licence, where it came from); an unknown licence is
// kept as unknown, never guessed (ADR-0011 §4.6, ADR-0321). The library is
// never read by a build, a package or the image: third-party weights do not
// enter the repository or anything that ships.
//
// A file the reader cannot use is refused with the cause and the next step,
// never stored and never silent. Control-thread code: file I/O, allocates,
// never throws; nothing here is reachable from a `process`.
#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace sonora::ampcab {

enum class LibraryKind { Nam, Ir };

// What the operator says a file may be used for. Unknown is a value, shown
// as such: unclear is never promoted to allowed.
enum class LibraryLicence { Own, CreativeCommons, Mit, Other, Unknown };

const char* licence_id(LibraryLicence l) noexcept;  // "own", "cc", "mit", "other", "unknown"
bool parse_licence(std::string_view id, LibraryLicence& out) noexcept;

struct ImportInfo {
    std::string name;  // empty: the file's own name without its extension
    LibraryLicence licence = LibraryLicence::Unknown;
    std::string licence_text;  // free text: "CC BY 4.0", the pack's own terms
    std::string origin;        // free text or a URL; may be empty
};

struct LibraryEntry {
    LibraryKind kind = LibraryKind::Nam;
    std::string sha256;
    std::string name;
    std::string path;           // absolute: the library's one copy
    std::string relative_path;  // "nam/<sha256>.nam": what a session stores with the sha256
    std::uint64_t bytes = 0;
    LibraryLicence licence = LibraryLicence::Unknown;
    std::string licence_text;
    std::string origin;
    std::string format;  // "nam 0.5.4 LSTM", "wav pcm 24-bit"
    double sample_rate = 0.0;
    // IR only.
    std::uint32_t channels = 0;
    double seconds = 0.0;
    // False when the card is there and the file is not, or its bytes no
    // longer hash to its name: listed, never loaded.
    bool present = true;
};

// The cabinet uses at most this much of a response (cab.h kMaxSeconds); a
// longer one is imported whole and the import says what will be heard.
constexpr double kIrUsedSeconds = 1.0;
// A response this long is not an impulse response of a cabinet.
constexpr double kIrMaxSeconds = 30.0;
constexpr std::uint64_t kLibraryMaxFileBytes = std::uint64_t{64} << 20;
constexpr std::size_t kLibraryNameMax = 96;

// `text` checked as a `.nam` the reader accepts. False with the cause and
// the next step in *why (one or two sentences for the operator).
bool check_nam(std::string_view text, std::string* format, double* sample_rate, std::string* why);
// `bytes` checked as a RIFF/WAVE file with PCM or float samples.
bool check_ir(std::string_view bytes, std::string* format, double* sample_rate, std::uint32_t* channels,
              double* seconds, std::string* why);

// The library's folder for this user: SONORA_TONE_LIBRARY_DIR when set, else
// $XDG_DATA_HOME/sonora/tonematch/library, else
// $HOME/.local/share/sonora/tonematch/library, else (Windows)
// %LOCALAPPDATA%\sonora\tonematch\library. Empty when none of them is set.
std::string default_library_root();

struct ImportResult {
    bool ok = false;
    bool already_there = false;  // the same bytes were in the library: nothing written
    LibraryEntry entry;
    std::string message;  // the refusal (cause, next step), or a notice the operator should read
};

class SharedLibrary {
public:
    explicit SharedLibrary(std::string root) : root_(std::move(root)) {}
    const std::string& root() const { return root_; }

    // One file. The kind is the extension's (.nam, .wav); anything else is
    // refused. Written under a temporary name and renamed, so a crash leaves
    // nothing or the whole file.
    ImportResult import_file(const std::string& path, const ImportInfo& info) const;
    // Every .nam and .wav under `dir` (recursive), each with `info` and its
    // own file name; one result per file, refusals included.
    std::vector<ImportResult> import_folder(const std::string& dir, const ImportInfo& info) const;

    // Entries of `kind` whose name contains `query` (case-insensitive ASCII;
    // empty: all), by name.
    std::vector<LibraryEntry> list(LibraryKind kind, const std::string& query = {}) const;
    bool find(const std::string& sha256, LibraryEntry& out) const;

    bool rename(const std::string& sha256, const std::string& name, std::string& why) const;
    // Refused, with `why` saying so, while `in_use` (the sha256s the open
    // session's plugins name) holds it, unless `even_if_in_use`: the caller
    // asked the operator first. The file and its card go together.
    bool remove(const std::string& sha256, const std::set<std::string>& in_use, bool even_if_in_use,
                std::string& why) const;

    // A session names an entry this machine does not have: the operator
    // points at a file. Imported only when its bytes hash to `sha256`.
    ImportResult relink(const std::string& sha256, const std::string& path, const ImportInfo& info) const;

private:
    std::string root_;
};

}  // namespace sonora::ampcab
