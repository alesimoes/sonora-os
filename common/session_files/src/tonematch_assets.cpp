// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match assets' copy and checks (tonematch_assets.h).
#include "sonora/session_files/tonematch_assets.h"
#include "sonora/session_files/tonematch_plugin_files.h"

#include <cstdio>
#include <filesystem>
#include <map>
#include <system_error>
#include <vector>

#include "sonora/platform/file.h"
#include "sonora/sha256.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/session_files/tonematch_asset_kinds.h"

namespace sonora::session_files {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kNam = ".nam";
constexpr std::string_view kTmp = ".tmp";
// A card is a small JSON object; a larger one is not read for its label.
constexpr std::uintmax_t kMaxCardBytes = 1u << 20;

bool ends_with(std::string_view s, std::string_view tail) {
    return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

bool is_regular_not_link(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(fs::symlink_status(p, ec)) && !ec;
}

bool is_dir_not_link(const fs::path& p) {
    std::error_code ec;
    return fs::is_directory(fs::symlink_status(p, ec)) && !ec;
}

// Reads at most `cap` bytes; false when unreadable or larger.
bool read_file(const fs::path& p, std::uintmax_t cap, std::string& out) {
    std::error_code ec;
    const std::uintmax_t size = fs::file_size(p, ec);
    if (ec || size > cap) return false;
    std::FILE* in = std::fopen(p.c_str(), "rb");
    if (in == nullptr) return false;
    out.assign(static_cast<std::size_t>(size), '\0');
    const std::size_t got = size == 0 ? 0 : std::fread(&out[0], 1, out.size(), in);
    const bool ok = got == out.size() && !std::ferror(in);
    std::fclose(in);
    return ok;
}

// sha256 of a file's bytes, empty when it cannot be read whole.
std::string hash_file(const fs::path& p) {
    std::FILE* in = std::fopen(p.c_str(), "rb");
    if (in == nullptr) return std::string();
    Sha256 h;
    std::vector<char> buffer(std::size_t{1} << 16);
    for (;;) {
        const std::size_t got = std::fread(buffer.data(), 1, buffer.size(), in);
        if (got > 0) h.update(buffer.data(), got);
        if (got < buffer.size()) break;
    }
    const bool ok = !std::ferror(in);
    std::fclose(in);
    return ok ? h.hex() : std::string();
}

// `from` through "<to>.tmp", synced and renamed over `to`. `digest` gets the
// sha256 of exactly the bytes written, so a model is checked against what
// the copy holds, not against a second read of a source that could change.
// `expect` (when not empty) refuses the rename unless it matches.
enum class CopyOutcome { Copied, SourceRefused, DestinationFailed };

CopyOutcome copy_file_synced(const fs::path& from, const fs::path& to, const std::string& expect,
                             std::string& why) {
    const fs::path tmp = to.string() + std::string(kTmp);
    std::error_code ec;
    fs::remove(tmp, ec);
    std::FILE* in = std::fopen(from.c_str(), "rb");
    if (in == nullptr) {
        why = "cannot be read";
        return CopyOutcome::SourceRefused;
    }
    std::FILE* out = platform::create_exclusive(tmp.string());
    if (out == nullptr) {
        std::fclose(in);
        why = "cannot write " + tmp.string();
        return CopyOutcome::DestinationFailed;
    }
    Sha256 h;
    std::vector<char> buffer(std::size_t{1} << 16);
    bool ok = true;
    for (;;) {
        const std::size_t got = std::fread(buffer.data(), 1, buffer.size(), in);
        if (got > 0) {
            h.update(buffer.data(), got);
            if (std::fwrite(buffer.data(), 1, got, out) != got) ok = false;
        }
        if (got < buffer.size() || !ok) break;
    }
    const bool read_ok = !std::ferror(in);
    ok = ok && read_ok && platform::sync_data(out);
    std::fclose(in);
    ok = std::fclose(out) == 0 && ok;
    if (!read_ok) {
        fs::remove(tmp, ec);
        why = "cannot be read";
        return CopyOutcome::SourceRefused;
    }
    if (ok && !expect.empty() && h.hex() != expect) {
        fs::remove(tmp, ec);
        why = "its bytes do not match its name (corrupt or replaced); not copied";
        return CopyOutcome::SourceRefused;
    }
    if (ok) fs::rename(tmp, to, ec);
    if (!ok || ec) {
        fs::remove(tmp, ec);
        why = "copying it to " + to.string() + " failed";
        return CopyOutcome::DestinationFailed;
    }
    return CopyOutcome::Copied;
}

bool sync_new_dirs(const fs::path& to_root, bool made_assets, bool made_tonematch,
                   bool (*sync)(const std::string&), std::string& why) {
    const fs::path assets = to_root / "assets";
    const fs::path dir = to_root / kToneMatchAssetDir;
    if (!sync(dir.string())) {
        why = "cannot sync " + dir.string();
        return false;
    }
    if (made_tonematch && !sync(assets.string())) {
        why = "cannot sync " + assets.string();
        return false;
    }
    if (made_assets && !sync(to_root.string())) {
        why = "cannot sync " + to_root.string();
        return false;
    }
    return true;
}

}  // namespace

bool tonematch_asset_name(std::string_view name, bool card, std::string* sha) {
    ToneMatchAssetKind kind = ToneMatchAssetKind::Model;
    std::string hex;
    if (!tonematch_asset_kind(name, &kind, &hex)) return false;
    if (kind != (card ? ToneMatchAssetKind::Card : ToneMatchAssetKind::Model)) return false;
    if (sha != nullptr) *sha = hex;
    return true;
}

std::set<std::string> tonematch_references(std::string_view state) {
    std::set<std::string> out;
    for (const std::string& file : tonematch_referenced_files(state)) {
        ToneMatchAssetKind kind = ToneMatchAssetKind::Model;
        std::string sha;
        if (tonematch_asset_kind(file, &kind, &sha) && kind == ToneMatchAssetKind::Model) out.insert(sha);
    }
    for (const ToneMatchPluginModel& m : tonematch_plugin_models(document)) out.insert(m.sha256);
    return out;
}

int sweep_tonematch_partials(const std::string& folder) {
    const fs::path dir = fs::path(folder) / kToneMatchAssetDir;
    if (!is_dir_not_link(dir)) return 0;
    std::vector<fs::path> gone;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (ends_with(name, kTmp) && is_regular_not_link(it->path())) gone.push_back(it->path());
    }
    int n = 0;
    for (const fs::path& p : gone) {
        std::error_code rm;
        if (fs::remove(p, rm)) ++n;
    }
    return n;
}

bool copy_tonematch_assets(const std::string& from, const std::string& to,
                           bool (*sync_directory)(const std::string&), ToneMatchCopyReport& report,
                           std::string& why, bool* made_assets) {
    report = ToneMatchCopyReport{};
    if (made_assets != nullptr) *made_assets = false;
    bool (*sync)(const std::string&) = sync_directory != nullptr ? sync_directory : platform::sync_directory;
    const fs::path src = fs::path(from) / kToneMatchAssetDir;
    // A symlinked asset folder is not the session's: nothing is followed out.
    if (!is_dir_not_link(src)) return true;
    if (!is_dir_not_link(fs::path(from) / "assets")) return true;

    std::vector<std::string> names;
    std::error_code ec;
    for (fs::directory_iterator it(src, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (tonematch_asset_kind(name)) names.push_back(name);
    }
    if (ec) {
        why = "cannot list " + src.string() + ": " + ec.message();
        return false;
    }
    if (names.empty()) return true;

    const fs::path assets = fs::path(to) / "assets";
    const fs::path dst = fs::path(to) / kToneMatchAssetDir;
    std::error_code st;
    if (fs::exists(fs::symlink_status(assets, st)) && !is_dir_not_link(assets)) {
        why = assets.string() + " is not a folder of the session";
        return false;
    }
    const bool new_assets = !fs::exists(fs::symlink_status(assets, st));
    const bool new_dir = !fs::exists(fs::symlink_status(dst, st));
    if (!new_dir && !is_dir_not_link(dst)) {
        why = dst.string() + " is not a folder of the session";
        return false;
    }
    fs::create_directories(dst, ec);
    if (ec) {
        why = "cannot create " + dst.string();
        return false;
    }
    if (made_assets != nullptr) *made_assets = new_assets;
    sweep_tonematch_partials(to);

    for (const std::string& name : names) {
        const fs::path in = src / name;
        const fs::path out = dst / name;
        if (!is_regular_not_link(in)) {
            report.refused.push_back(name + ": not a plain file");
            continue;
        }
        const std::uintmax_t size = fs::file_size(in, st);
        if (st || size > kMaxToneMatchAssetBytes) {
            report.refused.push_back(name + (st ? ": cannot be read" : ": larger than an asset may be"));
            continue;
        }
        std::string sha;
        ToneMatchAssetKind kind = ToneMatchAssetKind::Model;
        tonematch_asset_kind(name, &kind, &sha);
        // Every kind but the card is checked against its name.
        const bool model = tonematch_asset_hashed(kind);
        if (fs::exists(fs::symlink_status(out, st))) {
            if (!is_regular_not_link(out)) {
                report.refused.push_back(name + ": the destination is not a plain file");
                continue;
            }
            if (model) {
                // Content-addressed: right bytes there are never rewritten.
                // Wrong bytes under the name are no asset at all; the
                // verified copy below replaces them atomically.
                if (hash_file(out) == sha) {
                    ++report.present;
                    continue;
                }
            } else {
                std::string a, b;
                if (read_file(in, kMaxToneMatchAssetBytes, a) && read_file(out, kMaxToneMatchAssetBytes, b) &&
                    a == b) {
                    ++report.present;
                } else {
                    report.refused.push_back(name + ": a different card is already there; kept");
                }
                continue;
            }
        }
        std::string copy_why;
        // A source fault refuses that file; a destination fault fails.
        const CopyOutcome outcome = copy_file_synced(in, out, model ? sha : std::string(), copy_why);
        if (outcome == CopyOutcome::SourceRefused) {
            report.refused.push_back(name + ": " + copy_why);
            continue;
        }
        if (outcome == CopyOutcome::DestinationFailed) {
            why = name + ": " + copy_why;
            return false;
        }
        ++report.copied;
    }
    return sync_new_dirs(fs::path(to), new_assets, new_dir, sync, why);
}

std::vector<ToneMatchAssetIssue> check_tonematch_asset_files(const std::string& folder,
                                                             const std::set<std::string>& files) {
    std::vector<ToneMatchAssetIssue> out;
    const fs::path dir = fs::path(folder) / kToneMatchAssetDir;
    for (const std::string& file : files) {
        ToneMatchAssetKind kind = ToneMatchAssetKind::Model;
        std::string sha;
        if (!tonematch_asset_kind(file, &kind, &sha) || !tonematch_asset_hashed(kind)) continue;
        const fs::path p = dir / file;
        std::error_code ec;
        if (!fs::exists(fs::symlink_status(p, ec))) {
            out.push_back({sha, ToneMatchAssetFault::Missing, file});
            continue;
        }
        const std::uintmax_t size = fs::file_size(p, ec);
        if (!is_regular_not_link(p) || ec || size > kMaxToneMatchAssetBytes || hash_file(p) != sha) {
            out.push_back({sha, ToneMatchAssetFault::Corrupt, file});
        }
    }
    return out;
}

std::vector<ToneMatchAssetIssue> check_tonematch_assets(const std::string& folder,
                                                        const std::set<std::string>& shas) {
    std::set<std::string> files;
    for (const std::string& sha : shas) files.insert(sha + std::string(kNam));
    return check_tonematch_asset_files(folder, files);
}

std::set<std::string> tonematch_files_named(const std::string& folder, const model::Snapshot& document) {
    std::set<std::string> out;
    for (const model::InsertMix& m : document.mix.inserts) {
        if (!m.state) continue;
        const fs::path p = fs::path(folder) / m.state->file;
        std::string bytes;
        if (!is_regular_not_link(p) || !read_file(p, kMaxToneMatchAssetBytes, bytes)) continue;
        const std::set<std::string> named = tonematch_referenced_files(bytes);
        out.insert(named.begin(), named.end());
    }
    return out;
}

std::set<std::string> tonematch_models_named(const std::string& folder, const model::Snapshot& document) {
    std::set<std::string> out;
    for (const std::string& file : tonematch_files_named(folder, document)) {
        ToneMatchAssetKind kind = ToneMatchAssetKind::Model;
        std::string sha;
        if (tonematch_asset_kind(file, &kind, &sha) && kind == ToneMatchAssetKind::Model) out.insert(sha);
    }
    for (const ToneMatchPluginModel& m : tonematch_plugin_models(document)) out.insert(m.sha256);
    return out;
}

bool session_has_nc_asset(const std::string& folder) {
    const fs::path dir = fs::path(folder) / kToneMatchAssetDir;
    if (!is_dir_not_link(dir)) return false;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::string sha;
        if (!tonematch_asset_name(it->path().filename().string(), false, &sha)) continue;
        std::string card;
        if (!read_file(dir / (sha + ".card.json"), kMaxCardBytes, card)) return true;
        if (tonematch_card_non_commercial(card)) return true;
    }
    return false;
}

std::vector<std::string> tonematch_open_notices(const std::string& folder, const model::Snapshot& document) {
    std::vector<std::string> out;
    for (const ToneMatchAssetIssue& issue : check_tonematch_asset_files(folder, tonematch_files_named(folder, document))) {
        ToneMatchAssetKind kind = ToneMatchAssetKind::Model;
        tonematch_asset_kind(issue.file, &kind);
        const bool voice = kind != ToneMatchAssetKind::Model;
        const std::string what = voice ? "Tone Match: the Voice asset " : "Tone Match: the model ";
        const std::string effect = voice ? "; the Voice stage stays off without it"
                                         : "; the plugin passes audio through without it";
        const std::string path = std::string(kToneMatchAssetDir) + "/" + issue.file;
        out.push_back(issue.fault == ToneMatchAssetFault::Missing
                          ? what + path + " is missing from the session" + effect
                          : what + path + " does not match its content (corrupt or replaced)" + effect);
    }
    // A model Apply loaded through the plugin's file slots is named by the
    // state's files, not by its bytes (tonematch_plugin_files.h).
    for (std::string& line : tonematch_plugin_file_notices(folder, document)) out.push_back(std::move(line));
    if (session_has_nc_asset(folder) || session_has_nc_plugin_model(folder, document)) {
        out.push_back("Tone Match: this session holds a model for personal, non-commercial use only; "
                      "use it freely, but do not distribute what it renders");
    }
    return out;
}

}  // namespace sonora::session_files
