// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginHosting: an insert's values to its running chain, and what a host
// says back.
#include "sonora/plugin_hosting.h"
#include "plugin_hosting_internal.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <random>
#include <sstream>
#include <thread>
#include <tuple>

#include "sonora/api/state_block.h"
#include "sonora/json/json.h"
#include "sonora/model/insert_strips.h"
#include "sonora/plan_builder.h"
#include "sonora/plugin_editor_link.h"
#include "sonora/platform/process.h"
#include "sonora/plugin/host_control.h"
#include "sonora/plugin/probe_record.h"
#include "sonora/plugin_chain_runner.h"
#include "sonora/plugin_client/host_supervisor.h"
#include "sonora/plugin_client/plugin_client.h"
#include "sonora/plugin_scanner.h"
#include "sonora/session.h"
#include "sonora/sha256.h"

namespace sonora {

namespace {

// A value as a document operation: bypass, or the insert's whole list with
// this key set (§8, "Values moved in the plugin's own editor"). Several
// moves of one batch land on one list.
void record_value(std::vector<model::Operation>& ops, const model::Snapshot& doc, model::Id insert, bool bypass,
                  const std::string& key, float value) {
    if (bypass) {
        ops.push_back(model::SetInsertBypass{insert, value >= 0.5f});
        return;
    }
    model::SetInsertParams* set = nullptr;
    for (model::Operation& op : ops) {
        if (auto* s = model::get_if<model::SetInsertParams>(&op); s && s->insert == insert) set = s;
    }
    if (!set) {
        const model::InsertMix* m = doc.mix.find_insert(insert);
        ops.push_back(model::SetInsertParams{insert, m ? m->params : std::vector<model::ParamValue>{}});
        set = model::get_if<model::SetInsertParams>(&ops.back());
    }
    const auto k = std::find_if(set->params.begin(), set->params.end(),
                                [&](const model::ParamValue& p) { return p.key == key; });
    if (k != set->params.end()) k->value = value;
    else set->params.push_back({key, value});
}

}  // namespace

uint64_t PluginHosting::post_epoch(const Chain& c) const {
    if (c.store == kNone || c.store_epoch == 0) return 0;
    // The store changes only with a swap, which starts store_epoch again,
    // so every plan from store_epoch on names it. The playing plan when it
    // is one of them: the next callback takes the change. Before that, the
    // first plan with the store, published or not: held until the audio
    // thread adopts it (PR #77 RT audit M1).
    const PlaybackPlan* p = session_.plans().current();
    return std::max(c.store_epoch, p ? p->epoch : 0);
}

void PluginHosting::post(Chain& c, uint32_t instance, uint32_t param, float value) {
    const uint64_t epoch = post_epoch(c);
    if (epoch != 0 && session_.post_plugin_param(epoch, c.store, instance, param, value)) {
        // A newer value went: an older one waiting must not follow it.
        c.retry.erase({instance, param});
        return;
    }
    // A full ring, or no plan with the store yet: coalesced, the newest
    // value kept, never lost (#68 review item 3).
    c.retry[{instance, param}] = value;
}

void PluginHosting::flush_retry(Chain& c) {
    if (!c.running || c.running->down() || post_epoch(c) == 0) return;
    const uint64_t epoch = post_epoch(c);
    for (auto it = c.retry.begin(); it != c.retry.end();) {
        const auto [instance, param] = it->first;
        it = session_.post_plugin_param(epoch, c.store, instance, param, it->second) ? c.retry.erase(it)
                                                                                   : std::next(it);
    }
}

void PluginHosting::post_values(Chain& c, const model::Snapshot& doc, bool force) {
    if (!c.running || c.running->down() || !c.running->host()) return;
    if (post_epoch(c) == 0) {
        // The store is in no plan yet (just swapped in): posted once built()
        // names the plan that has it, against what it was seeded with.
        c.need_post = true;
        return;
    }
    c.need_post = false;
    const pc::Loaded& l = c.running->host()->loaded();
    for (uint32_t i = 0; i < c.running_spec.size() && i < l.instances.size(); ++i) {
        const model::Id id = c.running_spec[i].insert;
        const model::InsertMix* m = doc.mix.find_insert(id);
        const model::InsertMix now = m ? *m : model::InsertMix{id, false, {}, {}};
        model::InsertMix& was = c.posted[id];
        const bool silenced = c.solo != 0 && id != c.solo;
        const bool bypass = now.bypass || silenced;
        const bool was_bypass = was.bypass || c.solo_posted.count(id) != 0;
        if (force || bypass != was_bypass) post(c, i, plugin::kBypassParam, bypass ? 1.f : 0.f);
        if (silenced) {
            c.solo_posted.insert(id);
        } else {
            c.solo_posted.erase(id);
        }
        for (const model::ParamValue& v : now.params) {
            const auto old = std::find_if(was.params.begin(), was.params.end(),
                                          [&](const model::ParamValue& p) { return p.key == v.key; });
            const bool moved = old == was.params.end() || old->value != v.value;
            if (moved) c.live.erase({id, v.key});
            if (!force && !moved) continue;
            const auto& keys = l.instances[i].params;
            const auto d = std::find_if(keys.begin(), keys.end(), [&](const pc::ParamDesc& p) { return p.key == v.key; });
            if (d == keys.end()) continue;
            post(c, i, uint32_t(d - keys.begin()), std::min(std::max(v.value, d->min), d->max));
        }
        was = now;
    }
}

bool PluginHosting::take_messages(Chain& c, const model::Snapshot& doc, std::vector<model::Operation>& ops) {
    if (!c.running) return false;
    bool latency = false;
    for (const std::string& m : c.running->take_host_messages()) {
        pc::Type t{};
        if (pc::peek_type(m, t) && t == pc::Type::LatencyChanged) {
            latency = c.running->refresh_latency() || latency;
            continue;
        }
        handle_host_message(c.track, m, doc, ops);
    }
    return latency;
}

void PluginHosting::close_gestures(Chain& c, const model::Snapshot& doc, std::vector<model::Operation>& ops) {
    for (const auto& [key, t] : c.open_touches)
        if (insert_in(doc, t.insert)) record_value(ops, doc, t.insert, t.bypass, t.key, t.value);
    c.open_touches.clear();
}

bool PluginHosting::set_param(model::Id insert, const std::string& key, float value, std::string& why) {
    for (auto& [track, cp] : chains_) {
        Chain& c = *cp;
        for (uint32_t i = 0; i < c.running_spec.size(); ++i) {
            if (c.running_spec[i].insert != insert) continue;
            if (!c.running || c.running->down() || !c.running->host()) {
                why = "insert " + std::to_string(insert) + " is not running";
                return false;
            }
            // The running instance's own table (§8), never the catalog's.
            const pc::Loaded& l = c.running->host()->loaded();
            if (i >= l.instances.size()) break;
            const auto& keys = l.instances[i].params;
            const auto d = std::find_if(keys.begin(), keys.end(), [&](const pc::ParamDesc& p) { return p.key == key; });
            if (d == keys.end()) {
                why = "the plugin has no parameter \"" + key + "\"";
                return false;
            }
            if (!(value >= d->min && value <= d->max)) {
                why = key + " must be from " + std::to_string(d->min) + " to " + std::to_string(d->max);
                return false;
            }
            post(c, i, uint32_t(d - keys.begin()), value);
            c.live[{insert, key}] = value;
            return true;
        }
    }
    why = "insert " + std::to_string(insert) + " is not running";
    return false;
}

void PluginHosting::handle_host_message(model::Id track, const std::string& bytes, const model::Snapshot& doc,
                                        std::vector<model::Operation>& ops) {
    const auto it = chains_.find(track);
    if (it == chains_.end() || !it->second->running || !it->second->running->host()) return;
    Chain& c = *it->second;
    const pc::Loaded& l = c.running->host()->loaded();
    pc::Type t{};
    std::string e;
    if (!pc::peek_type(bytes, t)) return;
    // What the document needs to record (instance, param): the insert, and
    // the bypass or the parameter's stable key. False for neither.
    const auto describe = [&](uint32_t instance, uint32_t param, Chain::Touch& out) {
        if (instance >= c.running_spec.size() || instance >= l.instances.size()) return false;
        out.insert = c.running_spec[instance].insert;
        out.bypass = param == plugin::kBypassParam;
        if (out.bypass) return true;
        if (param >= l.instances[instance].params.size()) return false;
        out.key = l.instances[instance].params[param].key;
        return true;
    };
    const auto record = [&](uint32_t instance, uint32_t param, float value) {
        Chain::Touch d;
        if (describe(instance, param, d)) record_value(ops, doc, d.insert, d.bypass, d.key, value);
    };
    switch (t) {
        case pc::Type::ParamTouched: {
            pc::ParamTouched m;
            if (!pc::decode(bytes, m, e)) break;
            // The host never applies a touch itself (host_control.h): the
            // value goes to the chain tagged, through the ring, and is
            // remembered until its gesture ends.
            post(c, m.instance, m.param, m.value);
            Chain::Touch d;
            if (describe(m.instance, m.param, d)) {
                d.value = m.value;
                c.open_touches[{m.instance, m.param}] = std::move(d);
            }
            break;
        }
        case pc::Type::GestureEnd: {
            pc::GestureEnd m;
            if (!pc::decode(bytes, m, e)) break;
            post(c, m.instance, m.param, m.value);
            record(m.instance, m.param, m.value);
            c.open_touches.erase({m.instance, m.param});
            break;
        }
        case pc::Type::EditorClosed: {
            pc::EditorClosed m;
            if (!pc::decode(bytes, m, e)) break;
            for (const pc::TouchedValue& v : m.moved) record(m.instance, v.param, v.value);
            for (auto o = c.open_touches.begin(); o != c.open_touches.end();)
                o = o->first.first == m.instance ? c.open_touches.erase(o) : std::next(o);
            if (editor_link_ && m.instance < c.running_spec.size())
                editor_link_->editor_closed(c.running_spec[m.instance].insert,
                                            m.reason == pc::EditorCloseReason::HostStopping
                                                ? "its plug-in host stopped"
                                                : "");
            break;
        }
        case pc::Type::EditorOpened: {
            pc::EditorOpened m;
            if (editor_link_ && pc::decode(bytes, m, e)) editor_link_->editor_opened(m.request);
            break;
        }
        case pc::Type::EditorFailed: {
            // Shown, not trusted (host_supervisor.h): the text is the host's.
            pc::EditorFailed m;
            if (editor_link_ && pc::decode(bytes, m, e)) editor_link_->editor_failed(m.request, m.text);
            break;
        }
        case pc::Type::State: take_state_reply(track, bytes); break;
        case pc::Type::FileSet: take_file_set(track, bytes); break;
        case pc::Type::Fault: {
            pc::Fault m;
            if (!pc::decode(bytes, m, e)) break;
            const auto add = [](uint64_t& n, uint64_t count) {
                n = count > std::numeric_limits<uint64_t>::max() - n ? std::numeric_limits<uint64_t>::max()
                                                                     : n + count;
            };
            const model::TrackEdit* t = nullptr;
            for (const auto& tp : strips(doc))
                if (tp->id == track) t = tp.get();
            if (m.kind == pc::FaultKind::EventsDropped) {
                add(touches_lost_[track], m.count);
                if (c.lost_noticed || !t) break;
                c.lost_noticed = true;
                notices_.push_back(t->name +
                                   ": parameter moves from a plug-in editor on this track were lost on the way to "
                                   "the engine; the plug-in's values were read back and recorded, but one move "
                                   "may have become more than one undo step");
                break;
            }
            // Wire 4: with a count, the plugin's path calls (makePath,
            // mapPath) the host refused; it plays on, but a file it meant to
            // keep may be missing from the session, which the operator must
            // hear before relying on it. Said once a run, with the host's text.
            if (m.kind == pc::FaultKind::Plugin && m.count > 0) {
                if (m.instance < 0 || uint32_t(m.instance) >= c.running_spec.size() || !t) break;
                const model::Id insert = c.running_spec[uint32_t(m.instance)].insert;
                if (!c.paths_noticed.insert(insert).second) break;
                // Held (ADR-0029 §6): the operator must know before relying
                // on the session that a file the plugin keeps may be missing.
                for (const model::Insert& in : t->inserts)
                    if (in.id == insert)
                        hold(insert, where(*t, in) + ": the host refused a file path its plug-in asked for (" + m.text +
                                         "), so a file it keeps may not be saved with the session");
                break;
            }
            if (m.kind != pc::FaultKind::WorkRefused && m.kind != pc::FaultKind::ParamUnmapped) break;
            if (m.instance < 0 || uint32_t(m.instance) >= c.running_spec.size()) break;
            const model::Id insert = c.running_spec[uint32_t(m.instance)].insert;
            const bool work = m.kind == pc::FaultKind::WorkRefused;
            add(work ? work_refused_[insert] : param_unmapped_[insert], m.count);
            // The plugin plays on, so nothing stands: said once a run, and
            // the count carries the rest (ADR-0012 change G).
            if (!(work ? c.work_noticed : c.unmapped_noticed).insert(insert).second || !t) break;
            for (const model::Insert& in : t->inserts) {
                if (in.id != insert) continue;
                notices_.push_back(where(*t, in) +
                                   (work ? ": its worker refused messages (its queue was full), so work the "
                                           "plugin asked for may not have been done"
                                         : ": its editor changed a parameter it does not offer for recording "
                                           "(read-only or undeclared), so the session did not record that "
                                           "change; check it after the session is reopened"));
            }
            break;
        }
        default: break;
    }
}

bool PluginHosting::host_value(model::Id insert, const std::string& key, float& value) {
    for (auto& [track, cp] : chains_) {
        Chain& c = *cp;
        for (uint32_t i = 0; i < c.running_spec.size(); ++i) {
            if (c.running_spec[i].insert != insert) continue;
            if (!c.running || c.running->down() || !c.running->host()) return false;
            plugin_client::HostProcess& h = *c.running->host();
            if (key.empty()) {
                if (i >= plugin::kMaxInstances) return false;
                value = h.header().bypass[i].load(std::memory_order_relaxed);
                return true;
            }
            const pc::Loaded& l = h.loaded();
            if (i >= l.instances.size()) return false;
            const auto& keys = l.instances[i].params;
            const auto d = std::find_if(keys.begin(), keys.end(), [&](const pc::ParamDesc& p) { return p.key == key; });
            if (d == keys.end()) return false;
            const int64_t slot = plugin::param_slot(h.map(), i, uint32_t(d - keys.begin()));
            if (slot < 0) return false;
            const auto* table = reinterpret_cast<const std::atomic<float>*>(static_cast<const char*>(h.region()) +
                                                                            h.layout().values_offset);
            value = table[slot].load(std::memory_order_relaxed);
            return true;
        }
    }
    return false;
}

}  // namespace sonora
