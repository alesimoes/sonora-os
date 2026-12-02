// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/units.h"

#include <algorithm>
#include <numeric>
#include <utility>

#include "sonora/model/stereo_pair.h"

namespace sonora::analyze::synctracks {

namespace {

struct Sets {
    std::vector<std::size_t> parent;
    std::size_t find(std::size_t i) {
        while (parent[i] != i) i = parent[i] = parent[parent[i]];
        return i;
    }
    void join(std::size_t a, std::size_t b) {
        a = find(a), b = find(b);
        if (a != b) parent[std::max(a, b)] = std::min(a, b);
    }
};

}  // namespace

std::vector<UnitSpec> session_units(const model::Snapshot& s, const std::vector<std::uint64_t>& only) {
    std::vector<const model::TrackEdit*> tracks;
    if (s.edit)
        for (const auto& t : s.edit->tracks)
            if (t->kind == model::TrackKind::Audio) tracks.push_back(t.get());
    const std::size_t n = tracks.size();
    Sets sets{std::vector<std::size_t>(n)};
    std::iota(sets.parent.begin(), sets.parent.end(), 0);
    auto index_of = [&](model::Id id) {
        for (std::size_t i = 0; i < n; ++i)
            if (tracks[i]->id == id) return i;
        return n;
    };
    std::vector<std::string> unit_name(n);
    if (s.edit)
        for (const model::Group& g : s.edit->groups) {
            if (!g.active || !(g.attrs & model::kGroupEdit)) continue;
            std::size_t first = n;
            for (model::Id m : g.members) {
                const std::size_t i = index_of(m);
                if (i == n) continue;
                if (first == n) first = i, unit_name[i] = g.name;
                else sets.join(first, i);
            }
        }
    for (std::size_t a = 0; a < n; ++a)
        for (std::size_t b = a + 1; b < n; ++b) {
            std::string stem;
            if (tracks[a]->channels == 1 && tracks[b]->channels == 1 &&
                model::stereo_names_pair(tracks[a]->name, tracks[b]->name, stem) && tracks[a]->name != tracks[b]->name) {
                if (sets.find(a) == a && sets.find(b) == b && unit_name[a].empty()) unit_name[a] = stem;
                sets.join(a, b);
            }
        }
    std::vector<bool> wanted(n, only.empty());
    for (std::size_t i = 0; i < n; ++i)
        if (std::find(only.begin(), only.end(), tracks[i]->id) != only.end()) wanted[sets.find(i)] = true;
    std::vector<UnitSpec> out;
    std::vector<std::size_t> slot(n, n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t root = sets.find(i);
        if (!wanted[root]) continue;
        if (slot[root] == n) {
            slot[root] = out.size();
            out.push_back({unit_name[root].empty() ? tracks[root]->name : unit_name[root], {}});
        }
        out[slot[root]].track_ids.push_back(tracks[i]->id);
    }
    return out;
}

double session_bpm(const model::Snapshot& s) {
    return s.settings.tempo.empty() ? 120.0 : double(s.settings.tempo.front().bpm);
}

bool session_bpm_set(const model::Snapshot& s) {
    return !s.settings.tempo.empty() && double(s.settings.tempo.front().bpm) != 120.0;
}

int session_beats_per_bar(const model::Snapshot& s) {
    return s.settings.tempo.empty() ? 4 : int(std::max<std::uint32_t>(1, s.settings.tempo.front().meter[0]));
}

SessionUnitRenderer::SessionUnitRenderer(const vocalglue::SessionBedRenderer& bed) : bed_(bed) {
    const auto& snap = bed_.snapshot();
    if (!snap.edit) return;
    for (const auto& t : snap.edit->tracks) {
        if (t->kind != model::TrackKind::Audio) continue;
        for (const auto& p : t->playlists)
            if (p->id == t->active_playlist)
                for (const auto& r : p->regions) frames_ = std::max(frames_, r.end());
    }
}

bool SessionUnitRenderer::render(const UnitSpec& unit, std::vector<std::vector<float>>& members, std::string& error) {
    members.clear();
    if (frames_ <= 0) return error = "sync-tracks: the session holds no audio", false;
    // Rendered a frame long and cut back, so the rounding of seconds never
    // leaves the last frame out.
    const double to_s = double(frames_ + 1) / rate();
    // One buffer per member, moved in: a copy would cost another 58 MB per
    // five-minute member on every worker.
    members.reserve(unit.track_ids.size());
    for (auto id : unit.track_ids) {
        std::vector<float> one;
        // Pre-fader: the edit moves the take whatever its fader, and the
        // owner's session parks duplicates at -140 dB (BMB, BMB.dup2).
        if (!bed_.render_track(model::Id(id), 0.0, to_s, one, error, true)) return false;
        one.resize(std::size_t(frames_), 0.0f);
        members.push_back(std::move(one));
    }
    return true;
}

}  // namespace sonora::analyze::synctracks
