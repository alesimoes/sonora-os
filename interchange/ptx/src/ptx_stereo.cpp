// SPDX-License-Identifier: GPL-3.0-or-later
#include "ptx_stereo.h"

#include "sonora/model/stereo_pair.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace sonora::interchange {
namespace model = sonora::model;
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

std::int64_t diff(std::uint64_t a, std::uint64_t b) {
    return static_cast<std::int64_t>(a) - static_cast<std::int64_t>(b);
}
std::int64_t abs64(std::int64_t v) { return v < 0 ? -v : v; }

// The right side's audio is misplaced by its source offset minus its position
// against the left's, because the folded region has one of each.
std::int64_t misplacement(const PtxRegion& l, const PtxRegion& r) {
    return diff(r.offset_samples, r.start_samples) - diff(l.offset_samples, l.start_samples);
}

model::StereoSpan span_of(const PtxRegion& r) {
    return {static_cast<std::int64_t>(r.start_samples), static_cast<std::int64_t>(r.length_samples),
            static_cast<std::int64_t>(r.offset_samples)};
}

std::vector<model::StereoSpan> spans_of(const PtxTrack& t) {
    std::vector<model::StereoSpan> out;
    for (const PtxRegion& r : t.regions) out.push_back(span_of(r));
    return out;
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
    if (!model::stereo_names_pair(a.name, b.name, stem)) return {};
    by_marker = a.name != b.name;
    return stem;
}

std::string region_label(const std::string& name) {
    int side = -1;
    channel_key(name, side);
    return side < 0 ? name : name.substr(0, name.size() - 2);
}

// The regions of `a` and `b` that line up by the shared rule. With a side
// marker in the names, the track names already say left and right, so the
// clips need only line up in time; otherwise they must also share files (or
// differ only by the .L/.R token).
model::StereoMatch match_regions(const PtxDocument& d, const PtxTrack& a, const PtxTrack& b,
                                 bool by_marker) {
    model::StereoMatch m = model::match_stereo_spans(spans_of(a), spans_of(b));
    if (by_marker) return m;
    std::vector<std::pair<std::size_t, std::size_t>> kept;
    for (const auto& p : m.pairs) {
        if (sources_pair(d, a.regions[p.first], b.regions[p.second])) {
            kept.push_back(p);
        } else {
            m.lone_left.push_back(p.first);
            m.lone_right.push_back(p.second);
        }
    }
    m.pairs = std::move(kept);
    return m;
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
    const model::StereoMatch m = match_regions(d, a, b, by_marker);
    std::vector<std::int64_t> mate(a.regions.size(), -1);
    for (const auto& p : m.pairs) mate[p.first] = static_cast<std::int64_t>(p.second);
    for (std::size_t i = 0; i < a.regions.size(); ++i) {
        const PtxRegion& l = a.regions[i];
        if (mate[i] < 0) {
            ++lone;
            out.regions.push_back(stereo_region(l, l.source_index));
            continue;
        }
        const PtxRegion& r = b.regions[static_cast<std::size_t>(mate[i])];
        shift = std::max(shift, abs64(misplacement(l, r)));
        out.regions.push_back(stereo_region(l, r.source_index));
        out.regions.back().muted = l.muted && r.muted;
    }
    std::vector<bool> used(b.regions.size(), false);
    for (const auto& p : m.pairs) used[p.second] = true;
    for (std::size_t i = 0; i < b.regions.size(); ++i) {
        if (used[i]) continue;
        ++lone;
        out.regions.push_back(stereo_region(b.regions[i], b.regions[i].source_index));
    }
    return out;
}

constexpr std::size_t kNone = static_cast<std::size_t>(-1);

// Left track index -> its right track index, for pairs that fold.
struct Plan {
    std::vector<std::size_t> right_of;
    std::vector<bool> consumed;
    std::vector<bool> by_marker;
};

bool mono(const PtxTrack& t) { return t.channels < 2; }

void plan_marked(const PtxDocument& d, Plan& plan) {
    // Only mono tracks take part; a stereo track in between keeps its place.
    std::vector<std::string> names;
    std::vector<std::size_t> index;
    for (std::size_t i = 0; i < d.tracks.size(); ++i) {
        if (!mono(d.tracks[i])) continue;
        names.push_back(d.tracks[i].name);
        index.push_back(i);
    }
    for (const model::StereoPartner& p : model::find_stereo_partners(names)) {
        const std::size_t l = index[p.left], r = index[p.right];
        // A side marker alone must also share a clip, or two unrelated mono
        // tracks would be folded together.
        if (match_regions(d, d.tracks[l], d.tracks[r], true).pairs.empty()) continue;
        plan.right_of[l] = r;
        plan.consumed[r] = true;
        plan.by_marker[l] = true;
    }
}

// Equal names carry no side, so only neighbours pair, and by shared file.
void plan_equal(const PtxDocument& d, Plan& plan) {
    for (std::size_t i = 0; i + 1 < d.tracks.size(); ++i) {
        const PtxTrack& a = d.tracks[i];
        const PtxTrack& b = d.tracks[i + 1];
        const bool free = plan.right_of[i] == kNone && plan.right_of[i + 1] == kNone &&
                          !plan.consumed[i] && !plan.consumed[i + 1];
        std::string stem;
        if (free && mono(a) && mono(b) && a.name == b.name &&
            model::stereo_names_pair(a.name, b.name, stem) &&
            !match_regions(d, a, b, false).pairs.empty()) {
            plan.right_of[i] = i + 1;
            plan.consumed[i + 1] = true;
        }
    }
}

}  // namespace

void pair_stereo_tracks(PtxDocument& doc) {
    const std::size_t n = doc.tracks.size();
    Plan plan{std::vector<std::size_t>(n, kNone), std::vector<bool>(n, false),
              std::vector<bool>(n, false)};
    plan_marked(doc, plan);
    plan_equal(doc, plan);
    std::vector<PtxTrack> out;
    std::size_t pairs = 0, lone = 0;
    std::int64_t shift = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (plan.consumed[i]) continue;
        if (plan.right_of[i] == kNone) {
            out.push_back(doc.tracks[i]);
            continue;
        }
        const PtxTrack& a = doc.tracks[i];
        const PtxTrack& b = doc.tracks[plan.right_of[i]];
        bool by_marker = false;
        const std::string name = pair_name(a, b, by_marker);
        out.push_back(merge(doc, a, b, name, by_marker, lone, shift));
        ++pairs;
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
