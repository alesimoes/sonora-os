// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_trash_manifest.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "sonora/api/unused_media.h"
#include "sonora/json/json.h"
#include "sonora/media_folder_disk.h"
#include "sonora/media_references.h"
#include "sonora/platform/file.h"
#include "sonora/session_trash.h"
#include "sonora/sha256.h"

namespace sonora {

namespace fs = std::filesystem;

namespace {

constexpr int64_t kManifestFormat = 1;

bool confined(const std::string& path) {
    if (!api::is_session_relative_path(path)) return false;
    for (const char* dir : {kMediaAudioDir, kMediaRenderedDir}) {
        const std::string d = std::string(dir) + "/";
        if (path.size() > d.size() && path.compare(0, d.size(), d) == 0) return true;
    }
    return false;
}

bool u64_of(const json::Value* v, uint64_t& out) {
    int64_t n = 0;
    if (v == nullptr || !v->is_number() || !v->to_int64(n) || n < 0) return false;
    out = static_cast<uint64_t>(n);
    return true;
}

// The manifest and its temporary name, in the batch folder itself.
bool manifest_entry(const fs::recursive_directory_iterator& it) {
    const std::string name = it->path().filename().string();
    return it.depth() == 0 && (name == kTrashManifest || name == std::string(kTrashManifest) + ".tmp");
}

bool lexists(const fs::path& p) {
    std::error_code ec;
    return fs::symlink_status(p, ec).type() != fs::file_type::not_found;
}

}  // namespace

bool write_trash_manifest(const std::string& dir, const TrashManifest& m, std::string& why) {
    json::Value root = json::Value::object();
    root.set("format", json::Value::integer(kManifestFormat));
    root.set("batch", json::Value::string(m.batch));
    root.set("created_ms", json::Value::integer(static_cast<int64_t>(m.created_ms)));
    json::Value files = json::Value::array();
    for (const TrashManifest::Item& item : m.items) {
        if (!json::valid_utf8(item.path)) {
            why = "a path that is not UTF-8";
            return false;
        }
        json::Value f = json::Value::object();
        f.set("path", json::Value::string(item.path));
        f.set("bytes", json::Value::integer(static_cast<int64_t>(item.bytes)));
        f.set("head_sha256", json::Value::string(item.head_sha256));
        files.push(std::move(f));
    }
    root.set("files", std::move(files));
    std::string text;
    if (!json::write(root, text, why)) return false;
    const std::string target = (fs::path(dir) / kTrashManifest).string();
    const std::string tmp = target + ".tmp";
    std::FILE* f = std::fopen(tmp.c_str(), "wb");
    if (f == nullptr) {
        why = "cannot create " + tmp;
        return false;
    }
    const bool wrote = std::fwrite(text.data(), 1, text.size(), f) == text.size() &&
                       platform::sync_data(f);
    const bool closed = std::fclose(f) == 0;
    std::error_code ec;
    if (!wrote || !closed) {
        fs::remove(tmp, ec);
        why = "cannot write " + tmp;
        return false;
    }
    fs::rename(tmp, target, ec);
    if (ec) {
        why = "cannot rename " + tmp + ": " + ec.message();
        return false;
    }
    if (!platform::sync_directory(dir)) {
        why = "cannot sync " + dir;
        return false;
    }
    return true;
}

bool read_trash_manifest(const std::string& dir, TrashManifest& out, std::string& why) {
    out = TrashManifest{};
    const fs::path p = fs::path(dir) / kTrashManifest;
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(p, ec))) {
        why = "no manifest";
        return false;
    }
    std::ifstream in(p, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    json::Value root;
    json::Error error;
    if (!in || !json::parse(text, root, error) || !root.is_object()) {
        why = "the manifest does not parse";
        return false;
    }
    uint64_t format = 0;
    const json::Value* batch = root.find("batch");
    const json::Value* files = root.find("files");
    if (!u64_of(root.find("format"), format) || format != static_cast<uint64_t>(kManifestFormat) ||
        batch == nullptr || !batch->is_string() || !u64_of(root.find("created_ms"), out.created_ms) ||
        files == nullptr || !files->is_array()) {
        why = "the manifest is not one this engine writes";
        return false;
    }
    out.batch = batch->text();
    for (const json::Value& f : files->items()) {
        TrashManifest::Item item;
        const json::Value* path = f.is_object() ? f.find("path") : nullptr;
        const json::Value* head = f.is_object() ? f.find("head_sha256") : nullptr;
        if (path == nullptr || !path->is_string() || !u64_of(f.find("bytes"), item.bytes) ||
            head == nullptr || !head->is_string() || !confined(path->text())) {
            why = "the manifest names a file outside Audio Files and Rendered";
            return false;
        }
        item.path = path->text();
        item.head_sha256 = head->text();
        out.items.push_back(std::move(item));
    }
    return true;
}

bool trash_head_sha256(const std::string& path, std::string& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return false;
    std::string head(kTrashHeadBytes, '\0');
    const std::size_t got = std::fread(&head[0], 1, head.size(), f);
    const bool bad = std::ferror(f) != 0;
    std::fclose(f);
    if (bad) return false;
    head.resize(got);
    out = sha256_hex(head);
    return true;
}

void remove_trash_batch_if_empty(const std::string& dir) {
    std::error_code ec;
    std::vector<fs::path> dirs;
    bool left = false;
    for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type;
        const fs::file_status s = it->symlink_status(type);
        if (fs::is_directory(s)) {
            dirs.push_back(it->path());
        } else if (!manifest_entry(it)) {
            left = true;
        }
    }
    if (ec || left) {
        TrashManifest m;
        std::string why;
        if (read_trash_manifest(dir, m, why)) {
            m.items.clear();
            write_trash_manifest(dir, m, why);
        }
        return;
    }
    fs::remove(fs::path(dir) / kTrashManifest, ec);
    std::sort(dirs.begin(), dirs.end(),
              [](const fs::path& a, const fs::path& b) { return a.native().size() > b.native().size(); });
    for (const fs::path& d : dirs) fs::remove(d, ec);
    fs::remove(dir, ec);
}

bool unlink_trash_batch(const std::string& dir, uint64_t& done, std::string& failed,
                        std::string& left) {
    TrashManifest m;
    std::string why;
    if (!read_trash_manifest(dir, m, why)) {
        failed = dir;
        return false;
    }
    std::vector<TrashManifest::Item> items = m.items;
    std::sort(items.begin(), items.end(),
              [](const TrashManifest::Item& a, const TrashManifest::Item& b) { return a.path < b.path; });
    std::error_code ec;
    for (const TrashManifest::Item& item : items) {
        const fs::path f = fs::path(dir) / item.path;
        if (!lexists(f)) continue;
        // A manifest path that leaves the media folders, or an entry that is
        // no longer the regular file moved there, is not unlinked: it stays,
        // named below.
        if (!plain_media_file(dir, item.path, why)) continue;
        if (!fs::remove(f, ec) || ec) {
            failed = f.string();
            std::vector<TrashManifest::Item> rest;
            for (const TrashManifest::Item& i : m.items) {
                if (lexists(fs::path(dir) / i.path)) rest.push_back(i);
            }
            m.items = std::move(rest);
            write_trash_manifest(dir, m, why);
            return false;
        }
        ++done;
    }
    std::vector<fs::path> others;
    for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type;
        if (!fs::is_directory(it->symlink_status(type)) && !manifest_entry(it)) {
            others.push_back(it->path());
        }
    }
    if (ec) {
        failed = dir;
        return false;
    }
    std::sort(others.begin(), others.end());
    if (!others.empty()) left = others.front().string();
    // The manifest and the empty folders go; a folder with anything else in
    // it stays, listed with an empty manifest.
    remove_trash_batch_if_empty(dir);
    return true;
}

}  // namespace sonora
