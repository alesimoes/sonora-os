// SPDX-License-Identifier: GPL-3.0-or-later
//
// Render in place, the document's half: the printed file put in the session
// as one compound, and Unfreeze. Control thread.
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "render_in_place_run.h"
#include "sonora/model/operations.h"
#include "sonora/render_in_place.h"
#include "sonora/wav_reader.h"

namespace sonora {

namespace {

const char* undo_label(model::RenderKind k) {
    switch (k) {
        case model::RenderKind::Freeze: return "Freeze Track";
        case model::RenderKind::Commit: return "Commit Track";
        case model::RenderKind::Process: break;
    }
    return "Process Selection";
}

// What the render must find unchanged: the playlist the track plays and the
// inserts it runs.
bool same_basis(const model::TrackEdit& a, const model::TrackEdit& b) {
    if (&a == &b) return true;
    if (a.active_playlist != b.active_playlist || model::active_inserts(a) != model::active_inserts(b)) {
        return false;
    }
    for (const auto& p : a.playlists) {
        if (p->id != a.active_playlist) continue;
        for (const auto& q : b.playlists) {
            if (q->id == p->id) return q == p || *q == *p;
        }
    }
    return false;
}

}  // namespace

bool place_render(model::Document& document, const std::string& session_dir,
                  const RenderRequest& request, const RenderBasis& basis,
                  const RenderResult& rendered, std::vector<model::ReplicationUpdate>& updates,
                  std::string& error, const model::MemberCheck& check) {
    const std::string full = session_dir + "/" + rendered.relative_path;
    const auto refuse = [&](const std::string& why) {
        std::remove(full.c_str());
        error = why;
        return false;
    };
    const model::Snapshot now = document.current();
    const model::TrackEdit* track = render_track_of(now, request.track, nullptr);
    if (track == nullptr) return refuse("the track is gone; nothing was changed");
    if (!basis.track || !same_basis(*basis.track, *track) ||
        basis.bypass != insert_bypass(now, *track)) {
        return refuse(track->name +
                      " was edited while it rendered, so the print no longer matches it; "
                      "nothing was changed");
    }

    // The numbers come from the file, as for every source.
    WavReader file;
    std::string why;
    if (!file.open(full, why)) return refuse(rendered.relative_path + ": " + why);
    model::AddSource add;
    add.source.id = now.next_id;
    add.source.path = rendered.relative_path;
    add.source.channels = file.channels();
    add.source.length = file.frames();
    add.source.format = model::AudioFormat::Float32;
    add.source.time_reference = static_cast<int64_t>(file.time_reference());
    add.source.kind = model::SourceKind::Imported;
    file.close();

    model::Snapshot with;
    if (!model::apply(now, add, with, why)) return refuse(why);
    model::Id id = with.next_id;
    model::RenderPlacement p;
    p.track = request.track;
    p.kind = request.kind;
    p.start = rendered.start;
    p.source = add.source.id;
    p.only_insert = request.only_insert;
    p.name = request.name;
    std::vector<model::Member> members;
    const bool made = request.to_stereo
                          ? model::stereo_commit_members(with, p, id, members, why)
                          : model::render_members(with, p, [&id] { return id++; }, members, why);
    if (!made) {
        return refuse("the session refused the print: " + why);
    }
    model::Compound c;
    c.label = undo_label(request.kind);
    c.ops.push_back(add);
    for (model::Member& m : members) c.ops.push_back(std::move(m));
    model::ReplicationUpdate u;
    if (!document.apply(c, u, why, check)) return refuse("the session refused the print: " + why);
    updates.push_back(std::move(u));
    return true;
}

bool unfreeze_track(model::Document& document, model::Id track,
                    std::vector<model::ReplicationUpdate>& updates, std::string& error) {
    std::vector<model::Member> members;
    if (!model::unfreeze_members(document.current(), track, members, error)) return false;
    model::Compound c;
    c.label = "Unfreeze Track";
    c.ops = std::move(members);
    model::ReplicationUpdate u;
    if (!document.apply(c, u, error)) return false;
    updates.push_back(std::move(u));
    return true;
}

}  // namespace sonora
