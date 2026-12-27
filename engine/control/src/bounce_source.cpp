// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/bounce_source.h"

#include <algorithm>
#include <memory>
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

namespace {

bool on_master(const model::Snapshot& snapshot, model::Id insert) {
    const auto& chain = snapshot.edit->master_inserts;
    return std::any_of(chain.begin(), chain.end(), [insert](const model::Insert& i) { return i.id == insert; });
}

}  // namespace

bool bounce_source_plan(const model::Snapshot& snapshot, const api::BounceOptions& opts,
                        StemsPlan& out, std::string& error) {
    out = StemsPlan{};
    using Kind = api::BounceSourceKind;
    if (opts.source.kind == Kind::Main) {
        if (opts.before_insert == 0 || on_master(snapshot, opts.before_insert)) return true;
        error = "before= names no insert of the Master";
        return false;
    }
    out.folder = api::stems_folder(stems_export_name(snapshot, opts));
    return opts.source.kind == Kind::Output ? plan_outputs(snapshot, opts, out, error)
                                            : plan_tracks(snapshot, opts, out, error);
}

model::Snapshot bounce_source_snapshot(const model::Snapshot& snapshot, const StemsPlan& plan) {
    if (plan.stems.empty()) return snapshot;
    return stem_snapshot(snapshot, plan.stems.front());
}

namespace {

// The track as it enters its fader: only the lanes of its own inserts stay.
std::shared_ptr<const model::TrackEdit> prefader_track(const model::TrackEdit& t) {
    auto copy = std::make_shared<model::TrackEdit>(t);
    copy->output = model::kMasterOutput;
    copy->sends.clear();
    model::AutomationLanes kept;
    for (const auto& lane : copy->automation) {
        if (lane && lane->param == model::AutomationParam::Plugin) kept.push_back(lane);
    }
    copy->automation = std::move(kept);
    return copy;
}

}  // namespace

model::Snapshot bounce_prefader_snapshot(const model::Snapshot& snapshot, model::Id track) {
    model::Snapshot s = stem_snapshot(snapshot, Stem{std::string(), {track}});
    auto edit = std::make_shared<model::EditState>(*s.edit);
    for (auto& t : edit->tracks) {
        if (t->id == track) {
            t = prefader_track(*t);
        } else if (!t->inserts.empty()) {
            // Silent under the solo, yet a real-time-only plug-in there would
            // turn the render real time, and every host costs a process.
            auto quiet = std::make_shared<model::TrackEdit>(*t);
            quiet->inserts.clear();
            t = std::move(quiet);
        }
    }
    for (model::Bus& b : edit->buses) b.inserts.clear();
    for (model::Vca& v : edit->vcas) {
        v.members.erase(std::remove(v.members.begin(), v.members.end(), track), v.members.end());
    }
    edit->master_inserts.clear();
    edit->master_automation.clear();
    s.edit = std::move(edit);
    for (model::TrackMix& m : s.mix.tracks) {
        if (m.track != track) continue;
        m.gain_db = 0.0f;
        m.pan = 0.0f;
        m.mute = false;
    }
    s.mix.bus.gain_db = 0.0f;
    return s;
}

model::Snapshot bounce_before_snapshot(const model::Snapshot& snapshot, model::Id insert) {
    model::Snapshot s = snapshot;
    auto edit = std::make_shared<model::EditState>(*s.edit);
    auto& chain = edit->master_inserts;
    const auto at = std::find_if(chain.begin(), chain.end(), [insert](const model::Insert& i) { return i.id == insert; });
    if (at != chain.end()) {
        // By slot, not by place in the list: the chain runs in slot order.
        const std::uint8_t from = at->slot;
        chain.erase(std::remove_if(chain.begin(), chain.end(), [from](const model::Insert& i) { return i.slot >= from; }),
                    chain.end());
    }
    model::AutomationLanes kept;
    for (const auto& lane : edit->master_automation) {
        const bool stays = lane && lane->param == model::AutomationParam::Plugin &&
                           std::any_of(chain.begin(), chain.end(),
                                       [&lane](const model::Insert& i) { return i.id == lane->insert; });
        if (stays) kept.push_back(lane);
    }
    edit->master_automation = std::move(kept);
    s.edit = std::move(edit);
    s.mix.bus.gain_db = 0.0f;
    return s;
}

model::Snapshot bounce_render_snapshot(const model::Snapshot& snapshot, const api::BounceOptions& opts,
                                       const StemsPlan& plan) {
    // The parser lets tap=prefader through with exactly one track id.
    if (opts.pre_fader && !opts.source.ids.empty()) {
        return bounce_prefader_snapshot(snapshot, opts.source.ids.front());
    }
    if (opts.before_insert != 0) return bounce_before_snapshot(snapshot, opts.before_insert);
    return bounce_source_snapshot(snapshot, plan);
}

}  // namespace sonora
