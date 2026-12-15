// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild's proposal -> model::Plan (ADR-0379 §2). Not AuxBuilder:
// that one feeds a bus from tracks and puts one processor in slot 0, while a
// layer is fed by the guitar strip (a bus, often) and carries a chain of
// three; the naming and description helpers are shared.
#include "sonora/guitar_rebuild_plan.h"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "mix_planner_inserts.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"

namespace sonora {

using namespace model;
using planner_detail::describe;
using planner_detail::find_bus_named;
using planner_detail::num;

namespace {

// The AS EQ's own control ranges (plugins/native/eq): what the analyser may
// ask for is wider (ADR-0379 §3).
constexpr double kHpfMin = 10.0, kHpfMax = 2000.0;
constexpr double kLpfMin = 1000.0, kLpfMax = 22000.0;
constexpr double kLowShelfMin = 20.0, kLowShelfMax = 2000.0;
constexpr double kHighShelfMin = 1000.0, kHighShelfMax = 20000.0;
constexpr double kShelfQMin = 0.5, kShelfQMax = 1.5;
constexpr int kEqBells = 4;
// 24 dB/oct, the slope index of the AS EQ's passes: a layer is a band, not a tilt.
constexpr float kBandSlope = 3.0f;

// The strip the rebuild hangs off, with what it already uses.
struct GuitarStrip {
    std::string name;
    const std::vector<Insert>* inserts = nullptr;
    const std::vector<Send>* sends = nullptr;
};

bool find_strip(const EditState& e, Id target, GuitarStrip& out) {
    for (const auto& t : e.tracks) {
        if (t->id != target) continue;
        if (t->kind != TrackKind::Audio || t->channels == 0) return false;
        out = {t->name, &t->inserts, &t->sends};
        return true;
    }
    for (const Bus& b : e.buses) {
        if (b.id != target || b.implicit) continue;
        out = {b.name, &b.inserts, &b.sends};
        return true;
    }
    return false;
}

// The `count` lowest slots below `limit` that `used` leaves free.
template <typename Item>
std::vector<std::uint8_t> free_slots(const std::vector<Item>& used, std::uint8_t limit,
                                     std::size_t count) {
    std::vector<std::uint8_t> out;
    for (std::uint8_t s = 0; s < limit && out.size() < count; ++s) {
        const bool taken = std::any_of(used.begin(), used.end(),
                                       [s](const Item& x) { return x.slot == s; });
        if (!taken) out.push_back(s);
    }
    return out;
}

// Values are planned as the plugin can hold them; a cut says so.
struct Fitter {
    Plan& plan;
    std::string subject;

    float fit(double v, double lo, double hi, const char* what) {
        const double c = std::clamp(v, lo, hi);
        if (c != v) {
            plan.notes.push_back({subject, std::string(what) + " " + num(v, "%g") +
                                               " is past the AS control's range; set to " +
                                               num(c, "%g")});
        }
        return static_cast<float>(c);
    }
};

void set(std::vector<ParamValue>& params, const std::string& key, float value) {
    for (ParamValue& p : params) {
        if (p.key == key) {
            p.value = value;
            return;
        }
    }
    params.push_back({key, value});
}

// An AS EQ with every band off, so only what the plan sets is heard.
ProcessorSetting flat_eq() {
    ProcessorSetting p{kEqUri, "AS EQ", {}};
    for (const char* band : {"hpf_on", "lpf_on", "low_shelf_on", "high_shelf_on", "bell1_on",
                             "bell2_on", "bell3_on", "bell4_on"})
        set(p.params, band, 0.0f);
    return p;
}

// Which sections of one AS EQ a band took.
struct EqUse {
    bool hpf = false, lpf = false, low_shelf = false, high_shelf = false;
    int bells = 0;
};

// False when this EQ has no free section of the band's kind.
bool place_band(const api::RebuildEqBand& b, EqUse& use, ProcessorSetting& eq, Fitter& f) {
    using K = api::RebuildEqKind;
    switch (b.kind) {
    case K::HighPass:
        if (use.hpf) return false;
        use.hpf = true;
        set(eq.params, "hpf_on", 1.0f);
        set(eq.params, "hpf_freq", f.fit(b.freq_hz, kHpfMin, kHpfMax, "high-pass Hz"));
        return true;
    case K::LowPass:
        if (use.lpf) return false;
        use.lpf = true;
        set(eq.params, "lpf_on", 1.0f);
        set(eq.params, "lpf_freq", f.fit(b.freq_hz, kLpfMin, kLpfMax, "low-pass Hz"));
        return true;
    case K::LowShelf:
    case K::HighShelf: {
        const bool low = b.kind == K::LowShelf;
        bool& taken = low ? use.low_shelf : use.high_shelf;
        if (taken) return false;
        taken = true;
        const std::string k = low ? "low_shelf" : "high_shelf";
        set(eq.params, k + "_on", 1.0f);
        set(eq.params, k + "_freq",
            low ? f.fit(b.freq_hz, kLowShelfMin, kLowShelfMax, "low shelf Hz")
                : f.fit(b.freq_hz, kHighShelfMin, kHighShelfMax, "high shelf Hz"));
        set(eq.params, k + "_gain", static_cast<float>(b.gain_db));
        set(eq.params, k + "_q", f.fit(b.q, kShelfQMin, kShelfQMax, "shelf Q"));
        return true;
    }
    case K::Bell: {
        if (use.bells == kEqBells) return false;
        const std::string k = "bell" + std::to_string(++use.bells);
        set(eq.params, k + "_on", 1.0f);
        set(eq.params, k + "_freq", static_cast<float>(b.freq_hz));
        set(eq.params, k + "_gain", static_cast<float>(b.gain_db));
        set(eq.params, k + "_q", static_cast<float>(b.q));
        return true;
    }
    }
    return false;
}

// The corrective bands over as few AS EQs as hold them, in band order.
std::vector<ProcessorSetting> corrective_eqs(const std::vector<api::RebuildEqBand>& bands,
                                             Fitter& f) {
    std::vector<ProcessorSetting> eqs;
    std::vector<EqUse> uses;
    for (const api::RebuildEqBand& b : bands) {
        bool placed = false;
        for (std::size_t i = 0; i < eqs.size() && !placed; ++i)
            placed = place_band(b, uses[i], eqs[i], f);
        if (placed) continue;
        eqs.push_back(flat_eq());
        uses.emplace_back();
        place_band(b, uses.back(), eqs.back(), f);
    }
    return eqs;
}

ProcessorSetting layer_eq(const api::RebuildLayer& l, Fitter& f) {
    ProcessorSetting eq = flat_eq();
    set(eq.params, "hpf_on", 1.0f);
    set(eq.params, "hpf_freq", f.fit(l.low_hz, kHpfMin, kHpfMax, "band low Hz"));
    set(eq.params, "hpf_slope", kBandSlope);
    set(eq.params, "lpf_on", 1.0f);
    set(eq.params, "lpf_freq", f.fit(l.high_hz, kLpfMin, kLpfMax, "band high Hz"));
    set(eq.params, "lpf_slope", kBandSlope);
    if (l.notch) {
        set(eq.params, "bell1_on", 1.0f);
        set(eq.params, "bell1_freq", static_cast<float>(l.notch_hz));
        set(eq.params, "bell1_gain", static_cast<float>(l.notch_db));
        set(eq.params, "bell1_q", static_cast<float>(l.notch_q));
    }
    return eq;
}

// The layer's chain in slot order; every other control at its default.
std::vector<ProcessorSetting> layer_chain(const api::RebuildLayer& l, Fitter& f) {
    std::vector<ProcessorSetting> chain{layer_eq(l, f)};
    chain.push_back({kSaturatorUri, "AS Saturator",
                     {{"drive", static_cast<float>(l.drive_db)}, {"mix", 100.0f}}});
    if (l.width_pct != 100.0) {
        // The lows stay as they are: below 300 Hz the guitar must hold in mono.
        chain.push_back({kImagerUri, "AS Imager",
                         {{"width_low", 100.0f},
                          {"width_mid", static_cast<float>(l.width_pct)},
                          {"width_high", static_cast<float>(l.width_pct)}}});
    }
    return chain;
}

// Builds the steps in order; ids from `next`, strictly increasing.
struct StepWriter {
    Plan& plan;
    Id next;

    void insert(Id strip, std::uint8_t slot, const ProcessorSetting& p, const std::string& on,
                std::vector<std::size_t> needs) {
        AddInsert ai;
        ai.track = strip;
        ai.insert = next++;
        ai.slot = slot;
        ai.plugin.format = PluginFormat::Lv2;
        ai.plugin.id = p.uri;
        ai.plugin.name = p.name;
        ai.params = p.params;
        plan.steps.push_back({ai, "Put " + p.name + " on " + on, describe(p), std::move(needs)});
    }
    std::size_t bus(const std::string& name, Id& id) {
        AddBus ab;
        ab.bus = id = next++;
        ab.name = name;
        plan.steps.push_back({ab, "Add " + name + " bus",
                              "Guitar Rebuild layer, fed by a send from the guitar", {}});
        return plan.steps.size() - 1;
    }
    void send(Id strip, const std::string& from, std::uint8_t slot, Id bus,
              const api::RebuildLayer& l, std::size_t bus_step) {
        AddSend as;
        as.strip = strip;
        as.send = next++;
        as.slot = slot;
        as.bus = bus;
        as.mix.level_db = static_cast<float>(l.send_db);
        plan.steps.push_back({as, "Send " + from + " to " + l.name + " at " + num(l.send_db) +
                                      " dB",
                              "post-fader send: the layer follows the guitar's fader",
                              {bus_step}});
    }
};

bool check_session(const Snapshot& at, Id target, const api::RebuildProposal& p,
                   GuitarStrip& strip, std::string& why) {
    if (!find_strip(*at.edit, target, strip)) {
        why = "no audio track or aux bus " + std::to_string(target) + " to rebuild";
        return false;
    }
    for (const api::RebuildLayer& l : p.layers) {
        if (find_bus_named(*at.edit, l.name) != nullptr) {
            why = "a bus named \"" + l.name + "\" exists: rename or remove it, then suggest again";
            return false;
        }
    }
    if (at.edit->buses.size() + p.layers.size() > kMaxBuses) {
        why = "the session holds no more aux buses";
        return false;
    }
    return true;
}

bool check_resolves(const std::vector<ProcessorSetting>& procs, const PluginCatalog& catalog,
                    std::string& why) {
    for (const ProcessorSetting& p : procs) {
        if (!catalog.resolves(p.uri)) {
            why = "the host cannot load " + p.name + " (" + p.uri + ")";
            return false;
        }
    }
    return true;
}

}  // namespace

bool plan_guitar_rebuild(const Snapshot& at, Id target, const api::RebuildProposal& proposal,
                         Plan& out, std::string& why, const PluginCatalog* catalog) {
    if (!api::validate_rebuild_proposal(proposal, why)) return false;
    GuitarStrip strip;
    if (!check_session(at, target, proposal, strip, why)) return false;

    Plan plan;
    plan.label = kMixAssistStepLabel;
    plan.base_revision = at.revision;
    Fitter fit{plan, strip.name};
    const std::vector<ProcessorSetting> eqs = corrective_eqs(proposal.corrective_eq, fit);
    std::vector<std::vector<ProcessorSetting>> chains;
    for (const api::RebuildLayer& l : proposal.layers) {
        Fitter layer_fit{plan, l.name};
        chains.push_back(layer_chain(l, layer_fit));
    }

    const NativeSuiteCatalog native;
    const PluginCatalog& cat = catalog != nullptr ? *catalog : native;
    if (!check_resolves(eqs, cat, why)) return false;
    for (const auto& c : chains)
        if (!check_resolves(c, cat, why)) return false;

    const auto insert_slots = free_slots(*strip.inserts, kInsertSlots, eqs.size());
    const auto send_slots = free_slots(*strip.sends, kSendSlots, proposal.layers.size());
    if (insert_slots.size() < eqs.size() || send_slots.size() < proposal.layers.size()) {
        why = strip.name + " has no free " +
              (insert_slots.size() < eqs.size() ? "insert slot" : "send slot") +
              " for the rebuild";
        return false;
    }

    StepWriter w{plan, at.next_id};
    for (std::size_t i = 0; i < eqs.size(); ++i) w.insert(target, insert_slots[i], eqs[i], strip.name, {});
    for (std::size_t i = 0; i < proposal.layers.size(); ++i) {
        const api::RebuildLayer& l = proposal.layers[i];
        Id bus = 0;
        const std::size_t bus_step = w.bus(l.name, bus);
        w.send(target, strip.name, send_slots[i], bus, l, bus_step);
        for (std::size_t s = 0; s < chains[i].size(); ++s)
            w.insert(bus, static_cast<std::uint8_t>(s), chains[i][s], l.name, {bus_step});
    }
    if (plan.steps.empty()) {
        why = "the proposal has no corrective EQ and no layer";
        return false;
    }
    for (const std::string& n : proposal.notes) plan.notes.push_back({strip.name, n});
    out = std::move(plan);
    return true;
}

bool plan_to_mix_apply(const Plan& plan, api::MixPlanApply& out, std::string& why) {
    if (plan.steps.size() > api::kMaxMixPlanMembers) {
        why = "the plan has more than " + std::to_string(api::kMaxMixPlanMembers) + " steps";
        return false;
    }
    api::MixPlanApply a;
    a.base_revision = plan.base_revision;
    for (const PlanStep& s : plan.steps) {
        std::string bytes;
        if (!encode_operation(to_operation(s.op), bytes, why)) return false;
        a.members.push_back(std::move(bytes));
    }
    out = std::move(a);
    return true;
}

}  // namespace sonora
