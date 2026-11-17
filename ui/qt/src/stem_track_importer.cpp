// SPDX-License-Identifier: GPL-3.0-or-later
#include "stem_track_importer.h"

#include <algorithm>
#include <filesystem>

namespace sonora::ui {
using namespace model;

bool StemTrackImporter::import_stems(const std::vector<stems::RenderedStem>& stems,
                                     std::string* err) {
    const auto fail = [&](const std::string& why) {
        if (err != nullptr) *err = why;
        return false;
    };
    if (stems.empty()) return fail("no stems were produced");
    if (stems.size() > kMaxCompoundMembers / 3) return fail("too many stems for one step");

    const Snapshot& s = ctl_.snapshot();
    std::vector<std::string> names;
    std::vector<std::uint16_t> inputs;
    for (const auto& t : s.edit->tracks) {
        names.push_back(t->name);
        const TrackMix* m = s.mix.find(t->id);
        if (t->kind == TrackKind::Audio && m != nullptr) {
            for (std::uint16_t in : m->input) inputs.push_back(in);
        }
    }
    const auto has = [](const auto& list, const auto& v) {
        return std::find(list.begin(), list.end(), v) != list.end();
    };

    TimelineDocument& doc = ctl_.document();
    std::vector<Member> members;
    std::uint16_t next_input = 0;
    for (const auto& st : stems) {
        std::string name = st.name;
        for (int n = 2; has(names, name); ++n) name = st.name + " " + std::to_string(n);
        names.push_back(name);

        AddTrack t;
        t.track = doc.reserve_id();
        t.playlist = doc.reserve_id();
        t.name = name;
        t.playlist_name = name + ".01";
        t.channels = where_.channels;
        for (std::uint16_t c = 0; c < where_.channels; ++c) {
            while (has(inputs, next_input)) ++next_input;
            inputs.push_back(next_input);
            t.mix.input.push_back(next_input);
        }

        AddSource src;
        src.source.id = doc.reserve_id();
        src.source.path = "Audio Files/" + std::filesystem::path(st.path).filename().string();
        src.source.channels = where_.channels;
        src.source.length = where_.frames;
        src.source.format = AudioFormat::Float32;
        src.source.kind = SourceKind::Imported;

        PlaceRegion p;
        p.playlist = t.playlist;
        p.region.id = doc.reserve_id();
        p.region.name = name;
        p.region.position = where_.position;
        p.region.length = where_.frames;
        for (std::uint16_t c = 0; c < where_.channels; ++c) {
            p.region.channels.push_back({src.source.id, c});
        }
        members.push_back(std::move(t));
        members.push_back(std::move(src));
        members.push_back(std::move(p));
    }
    std::string problem;
    if (!doc.submit(Compound{std::move(members), "Split into Stems"}, problem)) {
        return fail("the session refused the stems: " + problem);
    }
    return true;
}

}  // namespace sonora::ui
