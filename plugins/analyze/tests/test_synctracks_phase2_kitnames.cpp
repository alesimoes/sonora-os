// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2, the proposed kit from names and groups (design 18.1,
// kit_names.h). Regression (owner's session, 2026-12-02): keyboards that
// bleed the drums were proposed as kit members with role "snare" because
// membership came from the timbre alone; the session's "Bateria" group and
// its track names said otherwise.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sync_harness.h"
#include "synctracks/phase2/drum_roles.h"
#include "synctracks/phase2/kit_names.h"

using namespace sonora::analyze::synctracks::phase2;

namespace {

struct Track {
    std::string name;
    DrumRole audio_role;  // what the timbre test said
    std::vector<std::string> groups;
};

struct Session {
    std::vector<TrackRole> roles;
    std::vector<TrackHits> hits;
    Phase2Settings settings;
};

Session session_of(const std::vector<Track>& tracks) {
    Session s;
    std::uint64_t id = 1;
    for (const Track& t : tracks) {
        TrackRole r;
        r.id = id;
        r.name = t.name;
        r.role = t.audio_role;
        r.role_confidence = t.audio_role == DrumRole::none ? 0.0 : 0.8;
        s.roles.push_back(r);
        TrackHits h;
        h.id = id;
        s.hits.push_back(h);
        for (const auto& g : t.groups) s.settings.track_groups.emplace_back(id, g);
        ++id;
    }
    return s;
}

std::vector<std::string> proposed(const Session& s) {
    std::vector<std::string> out;
    for (const auto& r : s.roles)
        if (r.proposed) out.push_back(r.name);
    return out;
}

const TrackRole* named(const Session& s, const std::string& name) {
    for (const auto& r : s.roles)
        if (r.name == name) return &r;
    return nullptr;
}

std::vector<Track> owner_tracks() {
    const std::vector<std::string> bateria{"Bateria"}, keys{"Teclado", "Bateria com..."};
    return {
        {"OVERS", DrumRole::overhead, bateria},
        {"BMB", DrumRole::kick, bateria},
        {"CX", DrumRole::snare, bateria},
        {"CXVerb", DrumRole::none, bateria},
        {"T1", DrumRole::tom, bateria},
        {"T2", DrumRole::tom, bateria},
        {"T3", DrumRole::tom, bateria},
        {"CH", DrumRole::hat, bateria},
        {"Teclado 1.dup1.L", DrumRole::snare, keys},
        {"Teclado2.dup1.L", DrumRole::none, keys},
        {"Teclado Disto R.R", DrumRole::snare, keys},
        {"Guit L", DrumRole::snare, {"Guitarras"}},
        {"Guit R", DrumRole::snare, {"Guitarras"}},
        {"BaixoL", DrumRole::kick, {"Baixo"}},
        {"guia", DrumRole::snare, {}},
        {"Mix", DrumRole::snare, {}},
    };
}

void words() {
    std::printf("kit names: words\n");
    CHECK(name_kind("OVERS") == NameKind::drum);
    CHECK(name_kind("BMB") == NameKind::drum);
    CHECK(name_kind("CXVerb") == NameKind::drum);
    CHECK(name_kind("T2") == NameKind::drum);
    CHECK(name_kind("CH") == NameKind::drum);
    CHECK(name_kind("OH L") == NameKind::drum);
    CHECK(name_kind("OHR") == NameKind::drum);
    CHECK(name_kind("Hi-Hat") == NameKind::drum);
    CHECK(name_kind("Bass Drum") == NameKind::drum);
    CHECK(name_kind("Bateria Ac\xC3\xBAstica") == NameKind::drum);
    CHECK(name_kind("Pratos") == NameKind::drum);
    CHECK(name_kind("Teclado 1.dup1.L") == NameKind::other);
    CHECK(name_kind("Teclado Disto R.R") == NameKind::other);
    CHECK(name_kind("BaixoL") == NameKind::other);
    CHECK(name_kind("Guit L") == NameKind::other);
    CHECK(name_kind("Mix") == NameKind::other);
    CHECK(name_kind("guia") == NameKind::other);
    CHECK(name_kind("Percuss\xC3\xA3o") == NameKind::other);
    CHECK(name_kind("Chorus") == NameKind::neutral);
    CHECK(name_kind("Audio 5") == NameKind::neutral);
    CHECK(name_kind("Overdub") == NameKind::neutral);
    CHECK(track_kind("Audio 5", {"Bateria"}) == NameKind::drum);
    CHECK(track_kind("Audio 5", {"Guitarras"}) == NameKind::other);
    CHECK(track_kind("Teclado 1", {"Bateria"}) == NameKind::other);
    CHECK(track_kind("Perc", {"Bateria"}) == NameKind::other);
}

void owner_session() {
    std::printf("kit names: the owner's session proposes the drums only\n");
    Session s = session_of(owner_tracks());
    bool confirmed = true;
    const auto kit = kit_membership(s.roles, s.hits, s.settings, 480.0, confirmed);
    const std::vector<std::string> want{"OVERS", "BMB", "CX", "CXVerb", "T1", "T2", "T3", "CH"};
    const std::vector<std::string> got = proposed(s);
    for (const auto& n : got) std::printf("    proposed %s\n", n.c_str());
    CHECK(got == want);
    CHECK(!confirmed);
    CHECK(kit.size() == want.size());
    const TrackRole* keys = named(s, "Teclado 1.dup1.L");
    CHECK(keys && !keys->proposed && !keys->in_kit && keys->role == DrumRole::none);
    const TrackRole* cx = named(s, "CX");
    CHECK(cx && cx->in_kit && cx->role == DrumRole::snare);
    const TrackRole* oh = named(s, "OVERS");
    CHECK(oh && oh->in_kit && oh->role == DrumRole::overhead);
}

void group_only() {
    std::printf("kit names: a neutral name in the drum group\n");
    Session s = session_of({{"Audio 7", DrumRole::none, {"Bateria"}},
                            {"Audio 8", DrumRole::snare, {"Guitarras"}},
                            {"Perc", DrumRole::snare, {"Bateria"}},
                            {"Audio 9", DrumRole::kick, {}}});
    bool confirmed = false;
    kit_membership(s.roles, s.hits, s.settings, 480.0, confirmed);
    CHECK(proposed(s) == std::vector<std::string>({"Audio 7"}));
}

void timbre_fallback() {
    std::printf("kit names: nothing named a drum, the timbre decides without the other instruments\n");
    Session s = session_of({{"Audio 1", DrumRole::kick, {}},
                            {"Audio 2", DrumRole::none, {}},
                            {"Teclado 1", DrumRole::snare, {}},
                            {"Audio 4", DrumRole::snare, {"Guitarras"}}});
    bool confirmed = false;
    kit_membership(s.roles, s.hits, s.settings, 480.0, confirmed);
    CHECK(proposed(s) == std::vector<std::string>({"Audio 1"}));
}

void operator_wins() {
    std::printf("kit names: the operator's ticks win\n");
    Session s = session_of(owner_tracks());
    s.settings.kit_ids = {2, 9};  // BMB and Teclado 1.dup1.L
    bool confirmed = false;
    const auto kit = kit_membership(s.roles, s.hits, s.settings, 480.0, confirmed);
    CHECK(confirmed);
    CHECK(kit == std::vector<std::uint64_t>({2, 9}));
    const TrackRole* keys = named(s, "Teclado 1.dup1.L");
    CHECK(keys && keys->in_kit && !keys->proposed && keys->role == DrumRole::snare);
    const TrackRole* cx = named(s, "CX");
    CHECK(cx && cx->proposed && !cx->in_kit);
}

}  // namespace

int main() {
    words();
    owner_session();
    group_only();
    timbre_fallback();
    operator_wins();
    return sync_test::finish("analyze_synctracks_phase2_kitnames");
}
