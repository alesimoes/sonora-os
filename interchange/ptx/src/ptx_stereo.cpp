// SPDX-License-Identifier: GPL-3.0-or-later
#include "ptx_stereo.h"

#include "sonora/interchange/stereo_names.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace sonora::interchange {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool ends_with(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() &&
           lower(s.substr(s.size() - suffix.size())) == lower(suffix);
}

bool has_audio_extension(const std::string& f) {
    return ends_with(f, ".wav") || ends_with(f, ".aif") || ends_with(f, ".aiff") ||
           ends_with(f, ".bwf");
}

// Replaces a ".L" / ".R" / ".1" / ".2" token before the extension (or at the
// end of a region name) by '#', so a left file and its right file compare
// equal. `side` is 0 for the left token, 1 for the right, -1 when none.
std::string channel_key(const std::string& file, int& side) {
    side = -1;
    std::string base = file;
    std::string ext;
    if (has_audio_extension(file)) {
        const std::size_t dot = file.find_last_of('.');
        base = file.substr(0, dot);
        ext = file.substr(dot);
    }
    if (base.size() >= 2 && base[base.size() - 2] == '.') {
        const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(base.back())));
        if (c == 'l' || c == '1') side = 0;
        if (c == 'r' || c == '2') side = 1;
        if (side >= 0) base.back() = '#';
    }
    return lower(base + ext);
}

// Edges this many samples apart still line up (a clip boundary the decoder or
// the engineer placed a few samples off); the folded region uses the left's.
constexpr std::int64_t kTolerance = 32;

std::int64_t diff(std::uint64_t a, std::uint64_t b) {
    return static_cast<std::int64_t>(a) - static_cast<std::int64_t>(b);
}
std::int64_t abs64(std::int64_t v) { return v < 0 ? -v : v; }

// The right side's audio is misplaced by its source offset minus its position
// against the left's, because the folded region has one of each.
std::int64_t misplacement(const PtxRegion& l, const PtxRegion& r) {
    return diff(r.offset_samples, r.start_samples) - diff(l.offset_samples, l.start_samples);
}

bool same_span(const PtxRegion& a, const PtxRegion& b) {
    return abs64(diff(a.start_samples, b.start_samples)) <= kTolerance &&
           abs64(diff(a.length_samples, b.length_samples)) <= kTolerance &&
           abs64(misplacement(a, b)) <= kTolerance;
}

bool sources_pair(const PtxDocument& d, const PtxRegion& l, const PtxRegion& r) {
    if (l.source_index == r.source_index) return true;
    if (l.source_index >= d.sources.size() || r.source_index >= d.sources.size()) return false;
    int ls = -1, rs = -1;
    const std::string lk = channel_key(d.sources[l.source_index].path, ls);
    const std::string rk = channel_key(d.sources[r.source_index].path, rs);
    return ls == 0 && rs == 1 && lk == rk;
}

// The common name, or the name with its side marker cut; empty when the two
// do not describe a pair.
std::string pair_name(const PtxTrack& a, const PtxTrack& b, bool& by_marker) {
    std::string stem;
    if (!stereo_names_pair(a.name, b.name, stem)) return {};
    by_marker = a.name != b.name;
    return stem;
}

std::string region_label(const std::string& name) {
    int side = -1;
    channel_key(name, side);
    return side < 0 ? name : name.substr(0, name.size() - 2);
}

// With a side marker in the names, the track names already say left and right, so the clips need
// only line up in time; their files may carry any names.
bool any_match(const PtxDocument& d, const PtxTrack& a, const PtxTrack& b, bool by_marker) {
    for (const PtxRegion& l : a.regions)
        for (const PtxRegion& r : b.regions)
            if (same_span(l, r) && (by_marker || sources_pair(d, l, r))) return true;
    return false;
}

PtxRegion stereo_region(const PtxRegion& r, std::int64_t right) {
    PtxRegion m = r;
    m.right_source_index = right;
    if (!m.name.empty()) m.name = region_label(m.name);
    return m;
}

PtxTrack merge(const PtxDocument& d, const PtxTrack& a, const PtxTrack& b,
               const std::string& name, bool by_marker, std::size_t& lone, std::int64_t& shift) {
    PtxTrack out;
    out.name = name;
    out.channels = 2;
    std::vector<bool> used(b.regions.size(), false);
    for (const PtxRegion& l : a.regions) {
        std::int64_t right = l.source_index;
        bool muted = l.muted;
        bool found = false;
        for (std::size_t i = 0; i < b.regions.size() && !found; ++i) {
            if (used[i] || !same_span(l, b.regions[i]) || !(by_marker || sources_pair(d, l, b.regions[i]))) continue;
            used[i] = found = true;
            right = b.regions[i].source_index;
            shift = std::max(shift, abs64(misplacement(l, b.regions[i])));
            muted = l.muted && b.regions[i].muted;
        }
        if (!found) ++lone;
        out.regions.push_back(stereo_region(l, right));
        out.regions.back().muted = muted;
    }
    for (std::size_t i = 0; i < b.regions.size(); ++i) {
        if (used[i]) continue;
        ++lone;
        out.regions.push_back(stereo_region(b.regions[i], b.regions[i].source_index));
    }
    return out;
}

}  // namespace

void pair_stereo_tracks(PtxDocument& doc) {
    std::vector<PtxTrack> out;
    std::size_t pairs = 0, lone = 0;
    std::int64_t shift = 0;
    for (std::size_t i = 0; i < doc.tracks.size(); ++i) {
        const PtxTrack& a = doc.tracks[i];
        if (a.channels < 2 && i + 1 < doc.tracks.size() && doc.tracks[i + 1].channels < 2) {
            const PtxTrack& b = doc.tracks[i + 1];
            bool by_marker = false;
            const std::string name = pair_name(a, b, by_marker);
            // A pair told only by a side marker must also share a clip, or two
            // unrelated mono tracks would be folded together.
            if (!name.empty() && (!by_marker || any_match(doc, a, b, by_marker))) {
                out.push_back(merge(doc, a, b, name, by_marker, lone, shift));
                ++pairs;
                ++i;
                continue;
            }
        }
        out.push_back(a);
    }
    doc.tracks = std::move(out);
    if (pairs > 0)
        doc.approximated.push_back(std::to_string(pairs) +
                                   " stereo track(s) inferred from track names (same name, or a left/right marker)");
    if (shift > 0)
        doc.approximated.push_back("stereo clips whose edges differ between sides use the left side's; "
                                   "the right side's audio shifts by up to " +
                                   std::to_string(shift) + " samples");
    if (lone > 0)
        doc.approximated.push_back(std::to_string(lone) +
                                   " clip(s) with no partner on the other channel play on both sides");
}

}  // namespace sonora::interchange
