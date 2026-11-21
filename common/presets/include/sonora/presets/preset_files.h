// SPDX-License-Identifier: GPL-3.0-or-later
//
// The file seam under the preset library (ADR-0330 §4). The library only
// ever joins a root it was given with names it generated itself, so this
// interface sees no user-typed text. The disk implementation is
// disk_preset_files.h; FakePresetFiles (fake_preset_files.h) keeps
// everything in memory for the contract tests.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace sonora::presets {

class PresetFiles {
public:
    virtual ~PresetFiles() = default;

    // Names (not paths) of the regular files directly in `dir`, any order.
    // A folder that does not exist lists as empty, not as an error.
    virtual bool list(const std::string& dir, std::vector<std::string>& names,
                      std::string& error) const = 0;

    // The whole file, refused (with `error`) past `max_bytes`, so a huge
    // file never reaches the parser.
    virtual bool read(const std::string& path, std::size_t max_bytes, std::string& out,
                      std::string& error) const = 0;

    // All or nothing: a reader sees the old bytes or the new ones, and a
    // power cut leaves one of the two (disk: temp file, fdatasync, rename,
    // directory sync). Creates `dir` when missing.
    virtual bool write_atomic(const std::string& dir, const std::string& name,
                              std::string_view bytes, std::string& error) = 0;

    // False with `error` when the file could not be removed; a missing file
    // is an error too, so the caller learns the id was stale.
    virtual bool remove(const std::string& path, std::string& error) = 0;
};

}  // namespace sonora::presets
