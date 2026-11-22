// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where a downloaded reference lives while it is analysed (ADR-0350 §4):
// `<cache>/online/<uuid>`, mode 0700, one directory per download, deleted
// when the analysis ends (the default) or kept when the user asked for it.
// Leftovers of a crash or a failed run are swept at the next start.
//
// Deletion is the dangerous part (plan risk R8), so it is narrow: only a
// directory directly under `<cache>/online`, named as a UUID, not a symlink,
// and holding the marker Sonora wrote when it created it. Nothing inside is
// followed: a symlink in it is removed as a link, never its target.
#pragma once

#include <string>

namespace sonora::ui_refx_online {

inline constexpr const char* kOnlineMarker = ".sonora-online";
// A kept download: the sweep leaves it alone.
inline constexpr const char* kOnlineKeep = ".sonora-keep";

class OnlineCache {
public:
    // `cache_root` is Sonora's cache directory; `online` is made under it.
    explicit OnlineCache(std::string cache_root);

    // A fresh `<cache>/online/<uuid>`, 0700, with the marker.
    bool create(std::string& dir, std::string& error);
    // Deletes `dir` when it is one of ours (see above); false and untouched
    // otherwise.
    bool remove(const std::string& dir);
    // At the end of an analysis: delete, or mark kept.
    bool release(const std::string& dir, bool keep_audio);
    // Deletes every leftover of ours that is not kept; returns how many.
    int sweep();
    // Deletes every download of ours, kept ones too ("Clear online references").
    int clear_all();

    const std::string& online_dir() const { return online_; }
    bool is_ours(const std::string& dir) const;

private:
    int remove_matching(bool include_kept);

    std::string online_;
};

bool is_uuid_name(const std::string& name);

}  // namespace sonora::ui_refx_online
