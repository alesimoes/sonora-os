// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginHosting: a setting a plug-in reads only when activated, changed while
// its chain runs (ADR-0237, amendment of 2026-12-27). The chain is created
// again beside the running one, from the state read out of it and the
// document's values, and bridged to as a chain edit is. Control thread only.
#include "sonora/plugin_hosting.h"
#include "plugin_hosting_internal.h"

#include <algorithm>
#include <utility>

#include "sonora/platform/process.h"
#include "sonora/plugin_client/host_supervisor.h"

namespace sonora {

namespace {

std::vector<float> wanted_values(const std::map<model::Id, std::vector<PreparedValue>>& prepared,
                                 const model::Snapshot& doc) {
    std::vector<float> out;
    for (const auto& [insert, values] : prepared) {
        const model::InsertMix* m = values.empty() ? nullptr : doc.mix.find_insert(insert);
        for (const PreparedValue& p : values) {
            float v = p.def;
            if (m) {
                for (const model::ParamValue& d : m->params)
                    if (d.key == p.key) v = d.value;
            }
            out.push_back(v);
        }
    }
    return out;
}

}  // namespace

// In the order of wanted_values().
std::vector<float> hosting_detail::prepared_values(
    const std::map<model::Id, std::vector<PreparedValue>>& prepared) {
    std::vector<float> out;
    for (const auto& [insert, values] : prepared)
        for (const PreparedValue& p : values) out.push_back(p.value);
    return out;
}

bool PluginHosting::reconfigure_waiting(const Chain& c, const model::Snapshot& doc) const {
    return c.reconfiguring || c.gate.waiting(prepared_values(c.prepared), wanted_values(c.prepared, doc));
}

void PluginHosting::set_printing(bool on) {
    if (supervisor_) supervisor_->set_printing(on);
}

bool PluginHosting::reconfiguring() const {
    return std::any_of(chains_.begin(), chains_.end(),
                       [&](const auto& c) { return reconfigure_waiting(*c.second, shown_); });
}

void PluginHosting::follow_reconfigure(Chain& c, const model::Snapshot& doc, uint64_t now_ms) {
    const std::vector<float> wanted = wanted_values(c.prepared, doc);
    const bool steady = c.running && !c.running->down() && !c.running->starting() && c.running->host();
    if (c.reconfiguring) {
        // Under way. Another value, a take, or a host that died meanwhile
        // starts it again: what is swapped in is the last value wanted.
        if (!steady || hold_reconfigure_ || wanted != prepared_values(c.pending_prepared)) defer_reconfigure(c);
        return;
    }
    // An edit's start reads the document's values itself.
    if (!steady || c.pending) {
        defer_reconfigure(c);
        return;
    }
    if (!c.gate.due(prepared_values(c.prepared), wanted, now_ms)) {
        drop_capture(c);
        return;
    }
    // A capture's own request is the only one that may be out.
    const bool asked = c.capture == 0 && state_requests_.track_pending(c.track);
    const bool file_out = std::any_of(file_sets_.begin(), file_sets_.end(),
                                      [&](const auto& f) { return f.second.track == c.track; });
    if (hold_reconfigure_ || c.solo != 0 || !c.open_touches.empty() || c.prev_slot != kNone || asked || file_out) {
        defer_reconfigure(c);
        return;
    }
    if (c.capture != 0) return;
    std::vector<Member> want;
    switch (can_respawn(c, doc, want)) {
        case Respawn::Wait: return;
        case Respawn::No:
            drop_capture(c);
            reconfigure_failed(c, doc, wanted, "a plug-in of its chain is no longer available");
            return;
        case Respawn::Yes: break;
    }
    if (!c.captured) {
        capture_states(c, doc);
        return;
    }
    const Flush read = std::move(*c.captured);
    c.captured.reset();
    if (!read.failed.empty()) {
        // Without its state it would lose what the operator hears now.
        reconfigure_failed(c, doc, wanted, read.failed.front());
        return;
    }
    std::map<model::Id, std::string> states;
    for (const StateRead& s : read.states) states[s.insert] = s.bytes;
    const std::map<model::Id, std::string> refused = c.host_refused;
    start_pending(c, doc, want, &states);
    if (c.pending) {
        c.reconfiguring = true;
        return;
    }
    // Not even spawned. The running chain is not at fault, so none stands.
    std::string why = c.start_failed;
    for (const auto& [insert, text] : c.host_refused)
        if (refused.count(insert) == 0) why = text;
    c.host_refused = refused;
    c.start_failed.clear();
    c.failed_spec.clear();
    reconfigure_failed(c, doc, wanted, why);
}

PluginHosting::Respawn PluginHosting::can_respawn(Chain& c, const model::Snapshot& doc, std::vector<Member>& want) {
    // Each plug-in as it runs: a rescan that lost one must not cost the
    // running chain (ADR-0012, the amendment of 2026-10-19).
    for (const Member& m : c.running_spec) {
        const Probe::State s = probe_for(m.plugin, m.channels)->state;
        if (s == Probe::State::Queued || s == Probe::State::Running) return Respawn::Wait;
        if (s != Probe::State::Ok) return Respawn::No;
    }
    const model::TrackEdit* track = nullptr;
    for (const auto& t : strips(doc))
        if (t->id == c.track) track = t.get();
    if (!track) return Respawn::No;
    if (!desired_spec(*track, doc, c)) return Respawn::Wait;
    for (const Member& m : document_members(*track))
        if (!c.missing.count(m.insert) && !c.refused.count(m.insert))
            want.push_back({m.insert, m.plugin, run_channels_of(c, m.insert)});
    if (want == c.running_spec) return Respawn::Yes;
    // The document wants another chain: show() starts that one, with these
    // values, or its start failed and the old one plays on.
    return c.start_failed.empty() ? Respawn::Wait : Respawn::No;
}

void PluginHosting::capture_states(Chain& c, const model::Snapshot& doc) {
    const uint64_t id = next_flush_++;
    Flush& f = flushes_[id];
    f.id = id;
    f.for_reconfigure = true;
    f.save_dir = session_dir();
    c.capture = id;
    for (uint32_t i = 0; i < c.running_spec.size(); ++i) {
        const model::Id insert = c.running_spec[i].insert;
        std::string who = "insert " + std::to_string(insert);
        for (const auto& t : strips(doc))
            for (const model::Insert& in : t->inserts)
                if (in.id == insert) who = where(*t, in);
        ask_state(f, c, i, who, false);
    }
    send_due_states(steady_ms());
    finish_flush_if_done(id);
}

void PluginHosting::drop_capture(Chain& c) {
    // One still out is answered to nobody (finish_flush_if_done).
    c.capture = 0;
    c.captured.reset();
}

void PluginHosting::defer_reconfigure(Chain& c) {
    drop_capture(c);
    if (c.reconfiguring) abandon_pending(c);
    c.gate.restart();
}

void PluginHosting::reconfigured(Chain& c) {
    c.reconfiguring = false;
    c.prepared = std::move(c.pending_prepared);
    c.pending_prepared.clear();
    c.gate.reset();
    drop_capture(c);
    for (const model::Id insert : c.reconfigure_held) held_.erase(insert);
    c.reconfigure_held.clear();
    // A drag still running: the values the old host had and the document
    // does not. Held until a plan names the new store.
    const pc::Loaded& l = c.running->host()->loaded();
    for (uint32_t i = 0; i < c.running_spec.size() && i < l.instances.size(); ++i) {
        const auto& keys = l.instances[i].params;
        for (uint32_t k = 0; k < keys.size(); ++k) {
            const auto v = c.live.find({c.running_spec[i].insert, keys[k].key});
            if (v != c.live.end()) c.retry[{i, k}] = std::min(std::max(v->second, keys[k].min), keys[k].max);
        }
    }
}

void PluginHosting::reconfigure_failed(Chain& c, const model::Snapshot& doc, const std::vector<float>& values,
                                       const std::string& why) {
    c.gate.fail(values);
    std::size_t at = 0;
    for (const auto& [insert, prepared] : c.prepared) {
        bool differs = false;
        for (const PreparedValue& p : prepared) {
            differs = differs || (at < values.size() && values[at] != p.value);
            ++at;
        }
        if (!differs) continue;
        for (const auto& t : strips(doc))
            for (const model::Insert& in : t->inserts)
                if (in.id == insert)
                    hold(insert, where(*t, in) + ": its new setting could not be applied, it plays with the one it had (" +
                                     why + "); it applies when the session is next opened");
        c.reconfigure_held.insert(insert);
    }
}

}  // namespace sonora
