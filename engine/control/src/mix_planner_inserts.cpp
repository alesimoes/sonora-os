// SPDX-License-Identifier: GPL-3.0-or-later
#include "mix_planner_inserts.h"

#include <algorithm>
#include <cstdio>

namespace sonora::planner_detail {

using namespace model;

std::string num(double v, const char* fmt) {
    char buf[48];
    std::snprintf(buf, sizeof buf, fmt, v);
    return buf;
}

std::string describe(const ProcessorSetting& p) {
    std::string s = p.name + " (" + p.uri + "):";
    for (const ParamValue& v : p.params) s += " " + v.key + " " + num(v.value, "%g") + ";";
    return s;
}

const Bus* find_bus_named(const EditState& e, const std::string& name) {
    for (const Bus& b : e.buses) {
        if (b.name == name) return &b;
    }
    return nullptr;
}

namespace {

// A slot neither the track nor an AddSend already in `plan` uses.
bool has_send_slot(const TrackEdit& t, const Plan& plan, std::uint8_t& slot) {
    for (std::uint8_t s = 0; s < kSendSlots; ++s) {
        bool taken = std::any_of(t.sends.begin(), t.sends.end(),
                                 [&](const Send& x) { return x.slot == s; });
        for (const PlanStep& st : plan.steps) {
            const auto* a = model::get_if<AddSend>(&st.op);
            if (a != nullptr && a->strip == t.id && a->slot == s) taken = true;
        }
        if (!taken) {
            slot = s;
            return true;
        }
    }
    return false;
}

}  // namespace

bool add_bus_insert(Plan& plan, std::size_t needs_step, Id target, const ProcessorSetting& proc,
                    Id& next, const PluginCatalog& catalog, const std::string& subject) {
    if (!catalog.resolves(proc.uri)) {
        plan.notes.push_back({subject, "put " + describe(proc) + " on it: the host cannot load " +
                                           proc.uri + ", so no insert is planned"});
        return false;
    }
    // The processor goes on the strip itself (ADR-0244: an aux bus and the
    // Master hold inserts), so one undo takes the bus, the sends and the
    // effect back.
    AddInsert ai;
    ai.track = target;
    ai.insert = next++;
    ai.slot = 0;
    ai.plugin.format = model::PluginFormat::Lv2;
    ai.plugin.id = proc.uri;
    ai.plugin.name = proc.name;
    ai.params = proc.params;
    std::vector<std::size_t> needs;
    if (needs_step != kNoStep) needs.push_back(needs_step);
    plan.steps.push_back({ai, "Put " + proc.name + " on " + subject, describe(proc),
                          std::move(needs)});
    return true;
}

void AuxBuilder::add(const std::string& bus_name, const std::vector<const TrackEdit*>& members,
                     float send_db, const std::string& why, ProcessorSetting proc) {
    add_levels(bus_name, members, std::vector<float>(members.size(), send_db), why,
               std::move(proc));
}

void AuxBuilder::add_levels(const std::string& bus_name,
                            const std::vector<const TrackEdit*>& members,
                            const std::vector<float>& levels_db, const std::string& why,
                            ProcessorSetting proc) {
    if (find_bus_named(*at.edit, bus_name) != nullptr) {
        plan.notes.push_back({bus_name, "a bus of that name exists: not added again"});
        return;
    }
    AddBus ab;
    ab.bus = next++;
    ab.name = bus_name;
    const std::size_t bus_step = plan.steps.size();
    plan.steps.push_back({ab, "Add " + bus_name + " bus", why, {}});
    for (std::size_t i = 0; i < members.size(); ++i) {
        const TrackEdit* m = members[i];
        const float send_db = i < levels_db.size() ? levels_db[i] : levels_db.back();
        std::uint8_t slot = 0;
        if (!has_send_slot(*m, plan, slot)) {
            plan.notes.push_back({"Track " + m->name, "no free send slot: no send to " + bus_name});
            continue;
        }
        AddSend as;
        as.strip = m->id;
        as.send = next++;
        as.slot = slot;
        as.bus = ab.bus;
        as.mix.level_db = send_db;
        plan.steps.push_back({as, "Send " + m->name + " to " + bus_name + " at " +
                                      num(send_db) + " dB",
                              "post-fader send; " + why, {bus_step}});
    }
    const NativeSuiteCatalog native;
    add_bus_insert(plan, bus_step, ab.bus, proc, next, catalog != nullptr ? *catalog : native,
                   bus_name);
    suggestions.push_back({bus_name, std::move(proc)});
}

}  // namespace sonora::planner_detail

namespace sonora {

bool NativeSuiteCatalog::resolves(const std::string& uri) const {
    static const char kPrefix[] = "urn:sonora:native:";
    return uri.size() > sizeof kPrefix - 1 && uri.compare(0, sizeof kPrefix - 1, kPrefix) == 0;
}

}  // namespace sonora
