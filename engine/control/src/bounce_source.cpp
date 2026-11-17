// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/bounce_source.h"

#include <utility>

namespace sonora {

namespace {

const model::Bus* find_bus(const model::Snapshot& s, model::Id id) {
    for (const model::Bus& b : s.edit->buses) {
        if (b.id == id) return &b;
    }
    return nullptr;
}

bool known_output(const model::Snapshot& s, model::Id id) {
    return id == model::kMasterOutput || find_bus(s, id) != nullptr;
}

bool tracks_of_output(const model::Snapshot& s, model::Id output, std::vector<model::Id>& ids) {
    for (const auto& t : s.edit->tracks) {
        if (stems_audible_audio(s, *t) && feeds_output(s, *t, output)) ids.push_back(t->id);
    }
    return !ids.empty();
}

bool plan_outputs(const model::Snapshot& s, const api::BounceOptions& o, StemsPlan& out,
                  std::string& error) {
    for (const uint64_t id : o.source.ids) {
        if (!known_output(s, id)) {
            error = "output " + std::to_string(id) + " is not the master or a bus of this session";
            return false;
        }
        Stem stem;
        stem.name = stems_output_name(s, id);
        if (!tracks_of_output(s, id, stem.tracks)) {
            error = "no unmuted audio track goes out on " + stem.name;
            return false;
        }
        out.stems.push_back(std::move(stem));
    }
    return true;
}

bool plan_tracks(const model::Snapshot& s, const api::BounceOptions& o, StemsPlan& out,
                 std::string& error) {
    Stem together;
    together.name = "Tracks";
    for (const uint64_t id : o.source.ids) {
        const model::TrackEdit* t = stems_find_track(s, id);
        if (t == nullptr || t->kind != model::TrackKind::Audio) {
            error = "track " + std::to_string(id) + " is not an audio track of this session";
            return false;
        }
        // A muted track would make a silent file that looks like a mistake.
        if (!stems_audible_audio(s, *t)) {
            error = "track \"" + t->name + "\" is muted; unmute it or leave it out of the bounce";
            return false;
        }
        if (o.each) {
            out.stems.push_back(Stem{t->name, {id}});
        } else {
            together.tracks.push_back(id);
            if (o.source.ids.size() == 1) together.name = t->name;
        }
    }
    if (!o.each) out.stems.push_back(std::move(together));
    return true;
}

}  // namespace

bool feeds_output(const model::Snapshot& snapshot, const model::TrackEdit& track,
                  model::Id output) {
    model::Id at = track.output;
    // Bounded by the bus count, so a loop in a damaged document ends.
    for (std::size_t hops = 0; hops <= snapshot.edit->buses.size(); ++hops) {
        if (at == output) return true;
        const model::Bus* b = at == model::kMasterOutput ? nullptr : find_bus(snapshot, at);
        if (b == nullptr) return false;
        at = b->output;
    }
    return false;
}

bool bounce_source_plan(const model::Snapshot& snapshot, const api::BounceOptions& opts,
                        StemsPlan& out, std::string& error) {
    out = StemsPlan{};
    using Kind = api::BounceSourceKind;
    if (opts.source.kind == Kind::Main) return true;
    out.folder = api::stems_folder(stems_export_name(snapshot, opts));
    return opts.source.kind == Kind::Output ? plan_outputs(snapshot, opts, out, error)
                                            : plan_tracks(snapshot, opts, out, error);
}

model::Snapshot bounce_source_snapshot(const model::Snapshot& snapshot, const StemsPlan& plan) {
    if (plan.stems.empty()) return snapshot;
    return stem_snapshot(snapshot, plan.stems.front());
}

}  // namespace sonora
