// SPDX-License-Identifier: GPL-3.0-or-later
//
// A trash batch's manifest.json and its folder on disk (ADR-0358 §4),
// session_trash.cpp's helpers:
//
//   {"format": 1, "batch": "2026-12-07-1630", "created_ms": <Unix ms>,
//    "files": [{"path": "Audio Files/x.wav", "bytes": <n>,
//               "head_sha256": "<SHA-256 of the first 64 KiB>"}]}
//
// A manifest naming a path outside "Audio Files/" or "Rendered/", or one
// that is no session-relative path, does not read: a restore never renames
// anywhere a remove could not have taken a file from.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sonora {

struct TrashManifest {
    std::string batch;
    uint64_t created_ms = 0;
    struct Item {
        std::string path;
        uint64_t bytes = 0;
        std::string head_sha256;
    };
    std::vector<Item> items;
};

// Written to a temporary name, synced, renamed over manifest.json, and the
// folder synced.
bool write_trash_manifest(const std::string& dir, const TrashManifest& m, std::string& why);
bool read_trash_manifest(const std::string& dir, TrashManifest& out, std::string& why);
// The SHA-256 of the file's first kTrashHeadBytes.
bool trash_head_sha256(const std::string& path, std::string& out);
// After a restore: the manifest and the empty folders go; anything else
// left keeps the batch, with an empty manifest, so it stays listed.
void remove_trash_batch_if_empty(const std::string& dir);
// Unlinks the files the batch's manifest lists, each still a regular file
// under its media folder, then the manifest and the empty folders. Nothing
// else is unlinked: a file the manifest does not list keeps the batch (with
// an empty manifest) and the first is named in `left`. `done` counts the
// files unlinked; on failure `failed` names the entry and the manifest
// lists what is left.
bool unlink_trash_batch(const std::string& dir, uint64_t& done, std::string& failed,
                        std::string& left);

}  // namespace sonora
