// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/analyze/vocal_glue_planner.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "sonora/model/insert_key.h"
#include "sonora/model/operations.h"

namespace sonora::analyze {
namespace {

using namespace model;

struct PluginName {
    const char* id;
    const char* name;
};
constexpr PluginName kNames[] = {{"eq", "Sonora EQ"},         {"deesser", "Sonora De-esser"},
                                 {"compressor", "Sonora Compressor"}, {"saturator", "Sonora Saturator"},
                                 {"vocal_balance", "Sonora Vocal Balance"}, {"reverb", "Sonora Reverb"},
                                 {"delay", "Sonora Delay"}};

const char* display_name(const std::string& id) {
    for (const auto& n : kNames)
        if (id == n.id) return n.name;
    return "";
}

std::string text(const char* f, double a = 0.0, double b = 0.0, double c = 0.0) {
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a, b, c);
    return buf;
}

double value_of(const ProposalStep& s, const char* id, double fallback) {
    for (const auto& p : s.params)
        if (p.id == id) return p.value;
    return fallback;
}

PluginRef plugin_ref(const std::string& id) {
    PluginRef ref;
    ref.format = PluginFormat::Lv2;
    ref.id = "urn:sonora:native:" + id;
    ref.name = std::string(display_name(id)) + kVocalGlueTag;
    ref.version = "1";
    return ref;
}

std::vector<ParamValue> values_of(const ProposalStep& s) {
    std::vector<ParamValue> v;
    for (const auto& p : s.params) v.push_back({p.id, static_cast<float>(p.value)});
    return v;
}

bool has_tag(const std::string& name) {
    const std::string tag = kVocalGlueTag;
    return name.size() >= tag.size() && name.compare(name.size() - tag.size(), tag.size(), tag) == 0;
}

// What each step does, from its own values.
std::string reason_for(const ProposalStep& s) {
    if (s.plugin_id == "eq")
        return text("High-pass %.0f Hz; body bell %.0f Hz ", value_of(s, "hpf_freq", 80.0), value_of(s, "bell1_freq", 300.0)) +
               text("%+.1f dB; presence bell %.0f Hz ", value_of(s, "bell1_gain", 0.0), value_of(s, "bell2_freq", 3000.0)) +
               text("%+.1f dB; air shelf %+.1f dB", value_of(s, "bell2_gain", 0.0), value_of(s, "high_shelf_gain", 0.0));
    if (s.plugin_id == "deesser")
        return text("Sibilance peaks over its typical level: %.0f Hz band, threshold %.1f dB, ratio %.1f:1",
                    value_of(s, "frequency", 6500.0), value_of(s, "threshold", 0.0), value_of(s, "ratio", 4.0));
    if (s.plugin_id == "compressor" && s.target == StepTarget::Track)
        return text("Level and dynamics: threshold %.1f dB, ratio %.1f:1; make-up %+.1f dB puts the vocal at its target against the bed",
                    value_of(s, "threshold", 0.0), value_of(s, "ratio", 2.0), value_of(s, "makeup", 0.0));
    if (s.plugin_id == "compressor")
        return text("Light ducking: the vocal keys this compressor, threshold %.1f dB, ratio %.1f:1, at most 2 dB of gain reduction",
                    value_of(s, "threshold", 0.0), value_of(s, "ratio", 2.0));
    if (s.plugin_id == "saturator") return text("Low drive %.1f dB: a little density", value_of(s, "drive", 0.0));
    if (s.plugin_id == "vocal_balance") return text("Resonance control, depth %.0f %%", value_of(s, "depth", 0.0));
    if (s.plugin_id == "reverb")
        return text("Short plate: decay %.2f s (RT60 at most 1.2 s), pre-delay %.0f ms; wet only, on its own aux",
                    value_of(s, "decay", 0.8), value_of(s, "predelay", 20.0));
    return text("Slap echo %.0f ms, filtered; wet only, on its own aux", value_of(s, "time_l", 120.0));
}

// Free insert and send slots of one strip, handed out lowest after the last used.
class Slots {
public:
    Slots(std::size_t count, const std::vector<std::uint8_t>& used) : used_(count, false), next_(0) {
        for (std::uint8_t u : used)
            if (u < count) {
                used_[u] = true;
                next_ = std::max<std::size_t>(next_, u + 1);
            }
    }
    bool take(std::uint8_t& slot) {
        for (int pass = 0; pass < 2; ++pass)
            for (std::size_t s = pass == 0 ? next_ : 0; s < used_.size(); ++s)
                if (!used_[s]) {
                    used_[s] = true;
                    slot = static_cast<std::uint8_t>(s);
                    return true;
                }
        return false;
    }

private:
    std::vector<bool> used_;
    std::size_t next_;
};

const TrackEdit* find_track(const Snapshot& at, const std::string& key) {
    for (const auto& t : at.edit->tracks)
        if (t->kind == TrackKind::Audio && (std::to_string(t->id) == key || t->name == key)) return t.get();
    return nullptr;
}

const Bus* find_bus(const Snapshot& at, const std::string& key) {
    for (const auto& b : at.edit->buses)
        if (std::to_string(b.id) == key || b.name == key) return &b;
    return nullptr;
}

std::vector<std::uint8_t> used_insert_slots(const std::vector<Insert>& inserts, const std::vector<const Insert*>& removed) {
    std::vector<std::uint8_t> used;
    for (const Insert& i : inserts)
        if (std::find(removed.begin(), removed.end(), &i) == removed.end()) used.push_back(i.slot);
    return used;
}

std::vector<const Insert*> tagged(const std::vector<Insert>& inserts) {
    std::vector<const Insert*> v;
    for (const Insert& i : inserts)
        if (has_tag(i.plugin.name)) v.push_back(&i);
    return v;
}

// One plan under construction: the ids it hands out and the steps it adds.
struct Builder {
    const Snapshot& at;
    Plan plan;
    Id next;
    explicit Builder(const Snapshot& s) : at(s), next(s.next_id) {}

    std::size_t add(Member op, std::string title, std::string reason, std::vector<std::size_t> needs = {}) {
        plan.steps.push_back({std::move(op), std::move(title), std::move(reason), std::move(needs)});
        return plan.steps.size() - 1;
    }
    void note(std::string subject, std::string body) { plan.notes.push_back({std::move(subject), std::move(body)}); }
};

void remove_previous(Builder& b, const std::vector<const Insert*>& old, const std::string& on) {
    for (const Insert* i : old)
        b.add(RemoveInsert{i->id}, "Replace the previous Vocal Glue insert on " + on + ": remove " + i->plugin.name,
              "A new analysis replaces the inserts an earlier one added");
}

bool add_insert(Builder& b, Id strip, Slots& slots, const ProposalStep& s, const std::string& on,
                std::vector<std::size_t> needs, std::size_t* index = nullptr, Id* insert_id = nullptr) {
    AddInsert op;
    op.track = strip;
    op.insert = b.next++;
    if (!slots.take(op.slot)) {
        b.note(display_name(s.plugin_id), "no free insert slot on " + on + ": not added");
        return false;
    }
    op.plugin = plugin_ref(s.plugin_id);
    op.params = values_of(s);
    if (insert_id) *insert_id = op.insert;
    const std::size_t i = b.add(op, std::string("Add ") + display_name(s.plugin_id) + " to " + on, reason_for(s), std::move(needs));
    if (index) *index = i;
    return true;
}

void add_chain(Builder& b, const TrackEdit& vocal, const std::vector<ProposalStep>& steps) {
    const auto old = tagged(vocal.inserts);
    remove_previous(b, old, vocal.name);
    Slots slots(kInsertSlots, used_insert_slots(vocal.inserts, old));
    for (const ProposalStep& s : steps)
        if (s.target == StepTarget::Track) add_insert(b, vocal.id, slots, s, vocal.name, {});
}

std::vector<std::uint8_t> used_send_slots(const std::vector<Send>& sends) {
    std::vector<std::uint8_t> used;
    for (const Send& s : sends) used.push_back(s.slot);
    return used;
}

// A new aux bus, the plugin on it and the vocal's send into it.
void add_aux(Builder& b, const TrackEdit& vocal, Slots& send_slots, const ProposalStep& s) {
    const char* label = s.plugin_id == "reverb" ? "Reverb" : "Delay";
    AddBus bus;
    bus.bus = b.next++;
    bus.name = vocal.name + " " + label;
    const std::size_t bus_step =
        b.add(bus, std::string("Add the ") + label + " return for " + vocal.name,
              "A new aux return: the vocal's own " + std::string(label) + ", apart from every other send");
    Slots bus_slots(kInsertSlots, {});
    add_insert(b, bus.bus, bus_slots, s, bus.name, {bus_step});
    AddSend send;
    send.strip = vocal.id;
    send.send = b.next++;
    if (!send_slots.take(send.slot)) {
        b.note(std::string(label) + " send", vocal.name + " has no free send slot: the send is not added");
        return;
    }
    send.bus = bus.bus;
    send.mix.level_db = static_cast<float>(s.send_db.value_or(-60.0));
    b.add(send, text("Send %.1f dB from ", s.send_db.value_or(0.0)) + vocal.name + " to " + bus.name,
          "Level that puts the vocal's direct sound 8-16 dB over its returns", {bus_step});
}

void add_cuts(Builder& b, const std::vector<BedCut>& cuts) {
    for (const BedCut& c : cuts) {
        const TrackEdit* t = find_track(b.at, c.track_id);
        if (!t) {
            b.note("Bed cut on '" + c.track_id + "'", "that track is not in the session: not added");
            continue;
        }
        const auto old = tagged(t->inserts);
        remove_previous(b, old, t->name);
        Slots slots(kInsertSlots, used_insert_slots(t->inserts, old));
        ProposalStep eq;
        eq.plugin_id = "eq";
        eq.params = {{"bell1_on", 1.0}, {"bell1_freq", c.freq_hz}, {"bell1_gain", c.gain_db}, {"bell1_q", c.q}};
        AddInsert op;
        op.track = t->id;
        op.insert = b.next++;
        if (!slots.take(op.slot)) {
            b.note("Sonora EQ", "no free insert slot on " + t->name + ": the cut is not added");
            continue;
        }
        op.plugin = plugin_ref("eq");
        op.params = values_of(eq);
        b.add(op, text("Cut %.1f dB at ", -c.gain_db) + text("%.0f Hz on ", c.freq_hz) + t->name,
              text("Leaves room at %.0f Hz for the vocal: a cut of at most 3 dB, one bell, no dynamics", c.freq_hz));
    }
}

void add_ducking(Builder& b, const TrackEdit& vocal, Slots& send_slots, const ProposalStep& s) {
    // The model keys an insert only on a track's chain (SetInsertKey, ADR-0058:
    // locate_track), never on an aux bus's. A named bus is therefore refused
    // with its reason, not placed unkeyed (an unkeyed compressor would be a
    // plain compressor on the bed, which is not what was measured).
    const TrackEdit* target = find_track(b.at, s.target_id);
    if (!target) {
        if (find_bus(b.at, s.target_id))
            b.note("Light ducking", "'" + s.target_id + "' is an aux bus: a side-chain key goes on a track's insert chain only (ADR-0058), not placed. Name the bed track to duck");
        else
            b.note("Light ducking", "no track '" + s.target_id + "' in the session: not placed");
        return;
    }
    // The slot is taken before anything is added, so a refusal leaves no orphan key aux.
    AddSend send;
    send.strip = vocal.id;
    if (!send_slots.take(send.slot)) {
        b.note("Ducking key send", vocal.name + " has no free send slot: ducking is not placed");
        return;
    }
    AddBus key;
    key.bus = b.next++;
    key.name = vocal.name + " Key";
    send.send = b.next++;
    const std::size_t key_step = b.add(key, "Add the key aux for ducking",
                                       "The vocal feeds this aux at unity; the compressor on '" + target->name + "' listens to it");
    send.bus = key.bus;
    send.mix.level_db = 0.0f;
    send.mix.mute = false;
    const std::size_t send_step = b.add(send, "Send the vocal to the key aux (0 dB)", "The key", {key_step});
    const auto old = tagged(target->inserts);
    remove_previous(b, old, target->name);
    Slots slots(kInsertSlots, used_insert_slots(target->inserts, old));
    std::size_t ins_step = 0;
    Id ins = 0;
    if (!add_insert(b, target->id, slots, s, target->name, {key_step, send_step}, &ins_step, &ins)) return;
    SetInsertKey sk;
    sk.track = target->id;
    sk.insert = ins;
    sk.key_bus = key.bus;
    b.add(sk, "Key the compressor on " + target->name + " by the vocal", "Side-chain: the bed gives way a little while the vocal sings",
          {key_step, ins_step});
}

}  // namespace

bool VocalGluePlanner::propose(const Snapshot& at, Plan& out, std::string& error) {
    if (!at.edit) {
        error = "vocal glue: the session is empty";
        return false;
    }
    if (!vocal_glue_proposal_valid(report_.proposal, error)) return false;
    const TrackEdit* vocal = find_track(at, report_.track_id);
    if (!vocal) {
        error = "vocal glue: the vocal track '" + report_.track_id + "' is not in the session";
        return false;
    }
    const auto& steps = report_.proposal.chain.steps;
    if (steps.empty() && report_.proposal.bed_cuts.empty()) {
        error = "vocal glue: the proposal is empty";
        return false;
    }

    Builder b(at);
    b.plan.label = "Vocal Glue: seat " + vocal->name;
    b.plan.base_revision = at.revision;
    add_chain(b, *vocal, steps);
    Slots send_slots(kSendSlots, used_send_slots(vocal->sends));
    for (const ProposalStep& s : steps)
        if (s.target == StepTarget::NewAux) add_aux(b, *vocal, send_slots, s);
    add_cuts(b, report_.proposal.bed_cuts);
    for (const ProposalStep& s : steps)
        if (s.target == StepTarget::Bus) add_ducking(b, *vocal, send_slots, s);

    for (const FeatureResidual& x : report_.proposal.chain.residuals)
        if (x.verdict != Verdict::Green)
            b.note(std::string("Measured: ") + x.value + " (" + verdict_name(x.verdict) + ")",
                   x.note.empty() ? "beyond what these blocks reach" : x.note);
    b.note("The vocal track's inserts", "A previous Vocal Glue insert is replaced; others on the track are kept and were not heard by the analysis");
    b.note("A/B loudness match", "Run with --ab-dir: the louder side is turned down so tone and dynamics are compared, not level");

    const std::string problem = plan_problem(b.plan);
    if (!problem.empty()) {
        error = problem;
        return false;
    }
    out = std::move(b.plan);
    return true;
}

}  // namespace sonora::analyze
