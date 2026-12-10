// SPDX-License-Identifier: GPL-3.0-or-later
#include "applied_report.h"

#include <algorithm>
#include <map>
#include <utility>

#include "sonora/model/fader_heard.h"
#include "sonora/model/op_codec.h"
#include "step_diff.h"

namespace sonora::ui {
namespace {

using model::Id;

// Names and places are read from the state AFTER the member, so a bus the
// same Apply created is named.
struct Names {
    const model::Snapshot& at;

    std::size_t track_index(Id id) const {
        if (!at.edit) return kNoTrack;
        const auto& t = at.edit->tracks;
        for (std::size_t i = 0; i < t.size(); ++i)
            if (t[i]->id == id) return i;
        return kNoTrack;
    }
    const model::Bus* bus(Id id) const {
        if (!at.edit) return nullptr;
        for (const model::Bus& b : at.edit->buses)
            if (b.id == id) return &b;
        return nullptr;
    }
    // A track without a name is "Track N", N the 1-based mixer position.
    std::string track_name(std::size_t i) const {
        const std::string& name = at.edit->tracks[i]->name;
        return name.empty() ? "Track " + std::to_string(i + 1) : name;
    }
    std::string track_label(std::size_t i) const {
        const std::string& name = at.edit->tracks[i]->name;
        return name.empty() ? track_name(i) : "Track " + name;
    }
    std::string strip(Id id) const {
        const std::size_t i = track_index(id);
        if (i != kNoTrack) return track_label(i);
        if (const model::Bus* b = bus(id)) return "Bus " + b->name;
        return id == model::kMasterOutput ? "Master" : "Strip " + std::to_string(id);
    }
};

std::string slot_letter(std::uint8_t slot) {
    return std::string(1, static_cast<char>('A' + slot));
}

const std::vector<model::Insert>* chain_of(const model::Snapshot& at, Id strip) {
    if (!at.edit) return nullptr;
    for (const auto& t : at.edit->tracks)
        if (t->id == strip) return &t->inserts;
    for (const model::Bus& b : at.edit->buses)
        if (b.id == strip) return &b.inserts;
    return nullptr;
}

// Where in the chain the new insert sits, read from the chain before it.
std::string place_in_chain(const model::Snapshot& before, const model::AddInsert& add) {
    const auto* chain = chain_of(before, add.track);
    const model::Insert* prev = nullptr;
    const model::Insert* next = nullptr;
    if (chain != nullptr) {
        for (const model::Insert& i : *chain) {
            if (i.slot < add.slot && (prev == nullptr || i.slot > prev->slot)) prev = &i;
            if (i.slot > add.slot && (next == nullptr || i.slot < next->slot)) next = &i;
        }
    }
    if (next != nullptr) return "before " + next->plugin.name;
    if (prev != nullptr) return "after " + prev->plugin.name;
    return "first in the chain";
}

std::string change(const std::string& after, const std::string& was) {
    return after + " (from " + was + ")";
}

struct Route {
    std::vector<std::string> names;
    std::size_t first_track = kNoTrack;
};

// One member's lines. `before` is the state the member starts from, `after`
// the state it ends in.
struct Builder {
    const model::Snapshot& before;
    const model::Snapshot& after;
    std::vector<AppliedLine>& out;
    std::map<Id, Route>& routes;
    std::vector<Id>& route_order;

    void line(std::string text, std::size_t track = kNoTrack) {
        out.push_back({std::move(text), track});
    }

    void set_mix(const model::SetMix& op) {
        const model::TrackMix* was = before.mix.find(op.mix.track);
        if (was == nullptr) return;
        const Names n{after};
        const std::string who = n.strip(op.mix.track);
        const std::size_t at = n.track_index(op.mix.track);
        if (was->gain_db != op.mix.gain_db) {
            // The fader moved under a lane that plays instead: nothing heard
            // changed, so it is not reported as adjusted.
            if (at != kNoTrack && !model::fader_heard(*after.edit->tracks[at], op.mix))
                line(who + ": not adjusted (volume automated; adjust the automation or set the "
                           "track to Off)",
                     at);
            else
                line(who + ": fader " + change(format_db(op.mix.gain_db), format_db(was->gain_db)),
                     at);
        }
        if (was->pan != op.mix.pan)
            line(who + ": pan " + change(format_pan(op.mix.pan), format_pan(was->pan)), at);
    }

    void set_bus_mix(const model::SetBusMix& op) {
        const model::BusMix* was = before.mix.find_bus(op.mix.bus);
        if (was == nullptr) return;
        const std::string who = Names{after}.strip(op.mix.bus);
        if (was->gain_db != op.mix.gain_db)
            line(who + ": fader " + change(format_db(op.mix.gain_db), format_db(was->gain_db)));
        if (was->pan != op.mix.pan)
            line(who + ": pan " + change(format_pan(op.mix.pan), format_pan(was->pan)));
    }

    void set_send_mix(const model::SetSendMix& op) {
        const model::SendMix* was = before.mix.find_send(op.mix.send);
        if (was == nullptr || was->level_db == op.mix.level_db || !after.edit) return;
        const Names n{after};
        for (const auto& t : after.edit->tracks) {
            for (const model::Send& s : t->sends) {
                if (s.id != op.mix.send) continue;
                line(n.strip(t->id) + ": send " + slot_letter(s.slot) + " to " + n.strip(s.bus) +
                         " " + change(format_db(op.mix.level_db), format_db(was->level_db)),
                     n.track_index(t->id));
            }
        }
    }

    void add_send(const model::AddSend& op) {
        const Names n{after};
        line(n.strip(op.strip) + ": send " + slot_letter(op.slot) + " to " + n.strip(op.bus) +
                 " at " + format_db(op.mix.level_db),
             n.track_index(op.strip));
    }

    void add_insert(const model::AddInsert& op) {
        const Names n{after};
        line(n.strip(op.track) + ": insert slot " + slot_letter(op.slot) + " = " + op.plugin.name +
                 " (" + place_in_chain(before, op) + ")",
             n.track_index(op.track));
    }

    void set_output(const model::SetOutput& op) {
        const Names n{after};
        const std::size_t ti = n.track_index(op.strip);
        // Only a track whose output really moves is listed.
        const std::size_t bi = Names{before}.track_index(op.strip);
        if (bi != kNoTrack && before.edit->tracks[bi]->output == op.output) return;
        auto it = routes.find(op.output);
        if (it == routes.end()) {
            route_order.push_back(op.output);
            it = routes.emplace(op.output, Route{}).first;
            it->second.first_track = ti;
        }
        const std::string name = ti != kNoTrack ? n.track_name(ti) : n.strip(op.strip);
        auto& names = it->second.names;
        if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    }

    // False for an operation this report has no place-wording for.
    bool member(const model::Operation& op) {
        if (const auto* o = op.get_if<model::SetMix>()) set_mix(*o);
        else if (const auto* o = op.get_if<model::SetBusMix>()) set_bus_mix(*o);
        else if (const auto* o = op.get_if<model::SetSendMix>()) set_send_mix(*o);
        else if (const auto* o = op.get_if<model::AddBus>()) line("Bus " + o->name + " created");
        else if (const auto* o = op.get_if<model::AddSend>()) add_send(*o);
        else if (const auto* o = op.get_if<model::AddInsert>()) add_insert(*o);
        else if (const auto* o = op.get_if<model::SetOutput>()) set_output(*o);
        else return false;
        return true;
    }
};

std::string count_words(int n, const char* one, const char* many) {
    return std::to_string(n) + (n == 1 ? one : many);
}

}  // namespace

std::vector<AppliedLine> build_applied_report(const model::Snapshot& before,
                                              const std::vector<std::string>& members) {
    std::vector<AppliedLine> out;
    if (!before.edit) return out;
    std::map<Id, Route> routes;
    std::vector<Id> route_order;
    model::Snapshot state = before;
    int unreadable = 0;
    int other = 0;
    for (const std::string& bytes : members) {
        model::Operation op;
        model::Snapshot next;
        std::string why;
        if (!model::decode_operation(bytes, op, why) || !model::apply(state, op, next, why)) {
            ++unreadable;
            continue;
        }
        Builder b{state, next, out, routes, route_order};
        if (!b.member(op)) ++other;
        state = std::move(next);
    }
    const Names n{state};
    for (const Id dest : route_order) {
        const Route& r = routes[dest];
        std::string names;
        for (const std::string& s : r.names) names += (names.empty() ? "" : ", ") + s;
        out.push_back({"Routed to " + n.strip(dest) + ": " + names, r.first_track});
    }
    if (other > 0)
        out.push_back({count_words(other, " other change", " other changes") +
                           " (not listed by place)",
                       kNoTrack});
    if (unreadable > 0)
        out.push_back({count_words(unreadable, " change", " changes") +
                           " could not be read back here; use Edit > Undo to review",
                       kNoTrack});
    return out;
}

std::string applied_report_text(const std::vector<AppliedLine>& lines) {
    std::string text;
    for (const AppliedLine& l : lines) text += "- " + l.text + "\n";
    return text;
}

}  // namespace sonora::ui
