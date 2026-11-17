// SPDX-License-Identifier: GPL-3.0-or-later
//
// Combine / Split (ADR-0279): the strip members of the Compound. Inserts are
// added anew on the new track with the old one's values, the way
// track.duplicate carries them; the engine's member check then refuses a
// plugin with no layout for the new channel count, by name.
#include <algorithm>
#include <map>
#include <utility>

#include "sonora/model/insert_key.h"
#include "stereo_combine_detail.h"

namespace sonora::model::stereo_detail {
namespace {

void copy_inserts(Compound& c, IdCounter& ids, const Snapshot& s, const TrackEdit& from, Id to,
                  std::map<Id, Id>& renamed) {
    for (const Insert& i : from.inserts) {
        const InsertMix* values = s.mix.find_insert(i.id);
        AddInsert add;
        add.track = to;
        add.insert = ids.take();
        add.slot = i.slot;
        add.plugin = i.plugin;
        if (values != nullptr) {
            add.params = values->params;
            add.state = values->state;
        }
        const Id id = add.insert;
        renamed[i.id] = id;
        c.ops.emplace_back(std::move(add));
        if (!i.active) c.ops.emplace_back(SetInsertActive{id, false});
        if (values != nullptr && values->bypass) c.ops.emplace_back(SetInsertBypass{id, true});
        if (i.key_bus != 0) c.ops.emplace_back(SetInsertKey{to, id, i.key_bus});
    }
}

void copy_sends(Compound& c, IdCounter& ids, const Snapshot& s, const TrackEdit& from, Id to,
                std::map<Id, Id>& renamed) {
    for (const Send& send : from.sends) {
        AddSend add;
        add.strip = to;
        add.send = ids.take();
        add.slot = send.slot;
        add.bus = send.bus;
        if (const SendMix* values = s.mix.find_send(send.id)) add.mix = *values;
        renamed[send.id] = add.send;
        c.ops.emplace_back(std::move(add));
    }
}

void copy_automation(Compound& c, const TrackEdit& from, Id to, const std::map<Id, Id>& inserts,
                     const std::map<Id, Id>& sends, std::vector<std::string>& dropped) {
    bool pan_dropped = false;
    for (const auto& lane : from.automation) {
        if (lane->param == AutomationParam::Pan) {
            pan_dropped = true;
            continue;
        }
        EditAutomation edit;
        edit.track = to;
        edit.param = lane->param;
        edit.from = 0;
        edit.to = kMaxInteger;
        edit.points = lane->points;
        edit.key = lane->key;
        if (lane->insert != 0) {
            const auto it = inserts.find(lane->insert);
            if (it == inserts.end()) continue;
            edit.insert = it->second;
        }
        if (lane->send != 0) {
            const auto it = sends.find(lane->send);
            if (it == sends.end()) continue;
            edit.send = it->second;
        }
        c.ops.emplace_back(std::move(edit));
    }
    if (pan_dropped &&
        std::find(dropped.begin(), dropped.end(), "pan automation") == dropped.end()) {
        dropped.emplace_back("pan automation");
    }
}

std::vector<Id> replaced(const std::vector<Id>& members, Id old, const std::vector<Id>& with,
                         Id gone) {
    std::vector<Id> out;
    for (const Id m : members) {
        if (m == gone) continue;
        if (m == old) {
            out.insert(out.end(), with.begin(), with.end());
        } else {
            out.push_back(m);
        }
    }
    return out;
}

bool holds(const std::vector<Id>& members, Id id) {
    return std::find(members.begin(), members.end(), id) != members.end();
}

}  // namespace

void copy_strip(Compound& c, IdCounter& ids, const Snapshot& s, const TrackEdit& from, Id to,
                std::vector<std::string>& dropped) {
    std::map<Id, Id> inserts, sends;
    copy_inserts(c, ids, s, from, to, inserts);
    copy_sends(c, ids, s, from, to, sends);
    if (from.output != kMasterOutput) c.ops.emplace_back(SetOutput{to, from.output});
    copy_automation(c, from, to, inserts, sends, dropped);
}

void carry_memberships(Compound& c, const EditState& e, Id old, const std::vector<Id>& replacements,
                       Id gone, std::vector<std::string>& dropped) {
    for (const Vca& v : e.vcas) {
        if (holds(v.members, old)) {
            c.ops.emplace_back(SetVca{v.id, v.name, replaced(v.members, old, replacements, gone)});
        }
    }
    for (const Folder& f : e.folders) {
        if (holds(f.members, old)) {
            c.ops.emplace_back(
                SetFolder{f.id, f.name, replaced(f.members, old, replacements, gone)});
        }
    }
    for (const Group& g : e.groups) {
        if (!holds(g.members, old)) continue;
        std::vector<Id> members = replaced(g.members, old, replacements, gone);
        if (members.size() < 2) {
            dropped.push_back("group \"" + g.name + "\"");
            continue;
        }
        c.ops.emplace_back(SetGroup{g.id, g.name, std::move(members), g.attrs, g.relative, g.active});
    }
}

}  // namespace sonora::model::stereo_detail
