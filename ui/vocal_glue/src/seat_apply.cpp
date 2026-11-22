// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_vocal_glue/seat_apply.h"

#include <algorithm>
#include <cstdlib>
#include <map>

#include "sonora/ui_vocal_glue/seat_blocks.h"

namespace sonora::ui_vocal_glue {

using ui_tone_match::ResolvedPlugin;

namespace {

struct Builder {
    ui_tone_match::PluginResolver& resolver;
    const std::function<model::Id()>& reserve_id;
    SeatApplyPlan& plan;
    std::string& why;

    bool add_insert(model::Id strip, const std::string& strip_name, std::vector<std::uint8_t>& slots,
                    const std::string& plugin_id, const std::vector<analyze::ProposalParam>& params) {
        if (slots.empty()) {
            why = "No free insert slot on " + strip_name + "; nothing was applied.";
            return false;
        }
        ResolvedPlugin rp;
        if (!resolver.resolve(plugin_id, rp, why)) return false;
        model::AddInsert op;
        op.track = strip;
        op.insert = reserve_id();
        op.slot = slots.front();
        slots.erase(slots.begin());
        op.plugin = rp.ref;
        for (const auto& q : params) {
            if (std::find(rp.param_keys.begin(), rp.param_keys.end(), q.id) == rp.param_keys.end()) {
                why = "The " + plugin_display_name(plugin_id) + " plugin has no parameter '" + q.id + "'; nothing was applied.";
                return false;
            }
            op.params.push_back({q.id, static_cast<float>(q.value)});
        }
        plan.compound.ops.push_back(std::move(op));
        return true;
    }
};

TrackRoom* find_track(SeatSessionView& s, model::Id id) {
    for (auto& t : s.tracks)
        if (t.id == id) return &t;
    return nullptr;
}

bool parse_id(const std::string& text, model::Id& out) {
    if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos) return false;
    out = static_cast<model::Id>(std::strtoull(text.c_str(), nullptr, 10));
    return out != 0;
}

std::string aux_name(const std::string& plugin_id) {
    return plugin_id == "reverb" ? "Glue Room" : plugin_id == "delay" ? "Glue Slap" : "Glue Aux";
}

}  // namespace

bool build_seat_plan(const analyze::VocalGlueProposal& selected, ui_tone_match::PluginResolver& resolver,
                     const SeatSessionView& session_in, const std::function<model::Id()>& reserve_id,
                     SeatApplyPlan& out, std::string& why) {
    SeatSessionView session = session_in;  // slots are consumed as they are used
    SeatApplyPlan plan;
    plan.compound.label = kSeatApplyLabel;
    Builder b{resolver, reserve_id, plan, why};
    TrackRoom* lead = find_track(session, session.lead);
    if (selected.chain.steps.empty() && selected.bed_cuts.empty()) {
        why = "There is nothing checked to apply.";
        return false;
    }
    if (!lead) {
        why = "The lead track is not in the session; nothing was applied.";
        return false;
    }
    const auto count = std::count_if(selected.chain.steps.begin(), selected.chain.steps.end(), [](const analyze::ProposalStep& s) {
        return s.target == analyze::StepTarget::Track;
    });
    if (static_cast<std::size_t>(count) > lead->free_inserts.size()) {
        why = "Needs " + std::to_string(count) + " free insert slot" + (count == 1 ? "" : "s") + " on " + lead->name +
              "; it has " + std::to_string(lead->free_inserts.size()) + ".";
        return false;
    }
    std::map<std::string, model::Id> aux;  // label -> bus id
    std::map<model::Id, std::vector<std::uint8_t>> aux_slots;
    for (const auto& s : selected.chain.steps) {
        if (s.target == analyze::StepTarget::Bus) {
            why = "Bus ducking is not written in this version; nothing was applied.";
            return false;
        }
        if (s.target == analyze::StepTarget::Track) {
            if (!b.add_insert(lead->id, lead->name, lead->free_inserts, s.plugin_id, s.params)) return false;
            continue;
        }
        const std::string label = s.target_id.empty() ? s.plugin_id : s.target_id;
        model::Id bus = 0;
        if (auto it = aux.find(label); it != aux.end()) {
            bus = it->second;
        } else {
            model::AddBus ab;
            ab.bus = bus = reserve_id();
            ab.name = aux_name(s.plugin_id);
            plan.compound.ops.push_back(ab);
            aux[label] = bus;
            for (std::uint8_t i = 0; i < model::kInsertSlots; ++i) aux_slots[bus].push_back(i);
        }
        if (!b.add_insert(bus, aux_name(s.plugin_id), aux_slots[bus], s.plugin_id, s.params)) return false;
        if (lead->free_sends.empty()) {
            why = "No free send slot on " + lead->name + "; nothing was applied.";
            return false;
        }
        model::AddSend send;
        send.strip = lead->id;
        send.send = reserve_id();
        send.slot = lead->free_sends.front();
        lead->free_sends.erase(lead->free_sends.begin());
        send.bus = bus;
        if (s.send_db) send.mix.level_db = static_cast<float>(*s.send_db);
        plan.compound.ops.push_back(send);
    }
    for (const auto& c : selected.bed_cuts) {
        model::Id id = 0;
        TrackRoom* t = parse_id(c.track_id, id) ? find_track(session, id) : nullptr;
        if (!t || t->id == session.lead) {
            why = "The bed track '" + c.track_id + "' is not in the session; nothing was applied.";
            return false;
        }
        const std::vector<analyze::ProposalParam> params = {
            {"bell1_freq", c.freq_hz}, {"bell1_gain", c.gain_db}, {"bell1_q", c.q}};
        if (!b.add_insert(t->id, t->name, t->free_inserts, "eq", params)) return false;
    }
    if (plan.compound.ops.size() > model::kMaxCompoundMembers) {
        why = "The proposal is too large to apply as one undo step.";
        return false;
    }
    out = std::move(plan);
    return true;
}

}  // namespace sonora::ui_vocal_glue
