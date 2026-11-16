// SPDX-License-Identifier: GPL-3.0-or-later
#include "essence_lookup.h"

#include <algorithm>
#include <vector>

namespace sonora::interchange {
namespace fs = std::filesystem;

namespace {

// Bounded: the folder is the user's own, but its size is not ours to trust.
std::vector<fs::path> matches_by_name(const fs::path& root, const std::string& base) {
    std::vector<fs::path> out;
    std::error_code ec;
    int seen = 0;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (++seen > 2000) break;
        if (it.depth() >= 1 && it->is_directory(ec)) it.disable_recursion_pending();
        if (it->path().filename() == base && it->is_regular_file(ec)) out.push_back(it->path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace

EssenceFind find_essence(const fs::path& dir, const std::string& rel, fs::path& found,
                         std::string& detail) {
    const std::string base = fs::path(rel).filename().string();
    // "../res" is where Pro Tools exports put external WAVs relative to the
    // AAF; the tree search below only looks downward, so it never finds it.
    for (const fs::path& c : {dir / rel, dir / base, dir / "Audio Files" / base,
                              dir / "Media" / base, dir / ".." / "res" / base,
                              dir / ".." / "Audio Files" / base}) {
        std::error_code ec;
        if (fs::is_regular_file(c, ec)) {
            found = c;
            return EssenceFind::Found;
        }
    }
    const std::vector<fs::path> m = matches_by_name(dir, base);
    if (m.empty()) return EssenceFind::Missing;
    if (m.size() == 1) {
        found = m[0];
        return EssenceFind::Found;
    }
    detail = "several files named " + base + ":";
    for (const fs::path& p : m) detail += " " + p.string();
    return EssenceFind::Ambiguous;
}

}  // namespace sonora::interchange
