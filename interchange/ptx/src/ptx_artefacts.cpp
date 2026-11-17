// SPDX-License-Identifier: GPL-3.0-or-later
#include "ptx_artefacts.h"

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace sonora::interchange {
namespace {

using Families = std::set<std::string>;

std::map<std::uint64_t, std::size_t> start_counts(const PtxTrack& t) {
    std::map<std::uint64_t, std::size_t> n;
    for (const auto& r : t.regions) ++n[r.start_samples];
    return n;
}

const std::string& source_name(const PtxDocument& d, const PtxRegion& r) {
    static const std::string none;
    return r.source_index < d.sources.size() ? d.sources[r.source_index].name : none;
}

// Families of the clips that have their start to themselves.
Families undisputed_families(const PtxDocument& d, const PtxTrack& t) {
    const auto starts = start_counts(t);
    Families f;
    for (const auto& r : t.regions)
        if (starts.at(r.start_samples) == 1) f.insert(ptx_source_family(source_name(d, r)));
    return f;
}

bool claimed_elsewhere(const std::vector<Families>& own, std::size_t track, const std::string& fam) {
    for (std::size_t i = 0; i < own.size(); ++i)
        if (i != track && own[i].count(fam)) return true;
    return false;
}

// 2: the track's name shares the family; 1: the family has an undisputed
// clip on the track; 0: neither.
int rank(const std::string& fam, const std::string& track_family, const Families& own) {
    if (fam == track_family) return 2;
    return own.count(fam) ? 1 : 0;
}

std::vector<bool> artefact_flags(const PtxDocument& d, const std::vector<Families>& claimed,
                                 std::size_t ti) {
    const PtxTrack& t = d.tracks[ti];
    const std::string track_family = ptx_source_family(t.name);
    const Families& own = claimed[ti];
    std::vector<int> ranks(t.regions.size());
    std::map<std::uint64_t, std::pair<std::size_t, int>> best;  // start -> clips, best rank
    for (std::size_t i = 0; i < t.regions.size(); ++i) {
        ranks[i] = rank(ptx_source_family(source_name(d, t.regions[i])), track_family, own);
        auto& b = best[t.regions[i].start_samples];
        ++b.first;
        if (b.first == 1 || ranks[i] > b.second) b.second = ranks[i];
    }
    std::vector<bool> drop(t.regions.size(), false);
    for (std::size_t i = 0; i < t.regions.size(); ++i) {
        const auto& b = best[t.regions[i].start_samples];
        const std::string fam = ptx_source_family(source_name(d, t.regions[i]));
        drop[i] = b.first > 1 && ranks[i] < b.second && claimed_elsewhere(claimed, ti, fam);
    }
    return drop;
}

// The same misread crossfade, on the far side of the join: it starts where a
// clip of the track's own name family ends, and its family has no other
// undisputed clip on the track.
void flag_join_artefacts(const PtxDocument& d, const std::vector<Families>& claimed,
                         std::size_t ti, std::vector<bool>& drop) {
    const PtxTrack& t = d.tracks[ti];
    const std::string track_family = ptx_source_family(t.name);
    const auto starts = start_counts(t);
    std::set<std::uint64_t> own_ends;
    std::map<std::string, std::size_t> undisputed;  // family -> clips with a start of their own
    for (std::size_t i = 0; i < t.regions.size(); ++i) {
        const auto& r = t.regions[i];
        const std::string fam = ptx_source_family(source_name(d, r));
        if (drop[i]) continue;
        if (fam == track_family) own_ends.insert(r.start_samples + r.length_samples);
        if (starts.at(r.start_samples) == 1) ++undisputed[fam];
    }
    for (std::size_t i = 0; i < t.regions.size(); ++i) {
        const auto& r = t.regions[i];
        const std::string fam = ptx_source_family(source_name(d, r));
        if (drop[i] || fam == track_family || !own_ends.count(r.start_samples)) continue;
        const bool alone = starts.at(r.start_samples) == 1 ? undisputed[fam] == 1 : undisputed[fam] == 0;
        drop[i] = alone && claimed_elsewhere(claimed, ti, fam);
    }
}

}  // namespace

std::string ptx_source_family(const std::string& name) {
    std::string f;
    for (char c : name) {
        if (c == '_' || c == '.' || c == '-' || c == ' ') break;
        f += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return f;
}

void drop_decoder_artefacts(PtxDocument& doc) {
    std::vector<Families> own;
    own.reserve(doc.tracks.size());
    for (const auto& t : doc.tracks) {
        own.push_back(undisputed_families(doc, t));
        own.back().insert(ptx_source_family(t.name));
    }

    std::vector<std::vector<bool>> flags;
    for (std::size_t ti = 0; ti < doc.tracks.size(); ++ti) {
        flags.push_back(artefact_flags(doc, own, ti));
        flag_join_artefacts(doc, own, ti, flags.back());
    }

    for (std::size_t ti = 0; ti < doc.tracks.size(); ++ti) {
        PtxTrack& t = doc.tracks[ti];
        std::vector<PtxRegion> kept;
        std::string names;
        std::size_t n = 0;
        for (std::size_t i = 0; i < t.regions.size(); ++i) {
            if (!flags[ti][i]) {
                kept.push_back(t.regions[i]);
                continue;
            }
            ++n;
            if (!names.empty()) names += ", ";
            names += t.regions[i].name.empty() ? source_name(doc, t.regions[i]) : t.regions[i].name;
        }
        if (n == 0) continue;
        t.regions = std::move(kept);
        doc.unsupported.push_back(
            std::to_string(n) + " decoder artefact clip(s) removed on track '" + t.name +
            "' (libptformat read crossfades as clips from other tracks): " + names);
    }
}

}  // namespace sonora::interchange
