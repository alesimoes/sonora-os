// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginHosting: what the state block and the notices say of each insert.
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

// ---- what the operator is told (item 5)

void PluginHosting::note_refused_states(Chain& c, const model::Snapshot& doc) {
    // host_control.h: a state the plugin refuses does not refuse the chain;
    // Loaded says so per instance, and it is shown as a hash mismatch is.
    if (!c.running || !c.running->host()) return;
    const pc::Loaded& l = c.running->host()->loaded();
    for (uint32_t i = 0; i < c.running_spec.size() && i < l.instances.size(); ++i) {
        if (l.instances[i].state != pc::StateResult::Refused) continue;
        const model::Id insert = c.running_spec[i].insert;
        const model::InsertMix* m = doc.mix.find_insert(insert);
        if (!m || !m->state || c.state_lost.count(insert)) continue;
        c.state_lost[insert] = Chain::LostState{*m->state, "the plugin refused it"};
    }
}

void PluginHosting::recompute_faults(const model::Snapshot& doc) {
    std::map<model::Id, std::string> faults;
    for (const auto& tp : strips(doc)) {
        const model::TrackEdit& t = *tp;
        for (const model::Insert& in : t.inserts) {
            if (!in.active) continue;
            if (!ok_) {
                faults[in.id] = where(t, in) + " is not running: " + why_;
                continue;
            }
            const auto it = chains_.find(t.id);
            if (it == chains_.end()) continue;
            const Chain& c = *it->second;
            if (auto m = c.missing.find(in.id); m != c.missing.end()) {
                faults[in.id] = m->second;
                continue;
            }
            if (auto r = c.refused.find(in.id); r != c.refused.end()) {
                faults[in.id] = r->second;
                continue;
            }
            if (auto r = c.host_refused.find(in.id); r != c.host_refused.end()) {
                faults[in.id] = r->second;
                continue;
            }
            const auto member = [&](const std::vector<Member>& spec) {
                return std::find_if(spec.begin(), spec.end(), [&](const Member& m) { return m.insert == in.id; });
            };
            if (c.running && member(c.running_spec) != c.running_spec.end()) {
                const int32_t culprit = c.running->culprit();
                const auto idx = uint32_t(member(c.running_spec) - c.running_spec.begin());
                if (c.running->down()) {
                    if (culprit < 0 || uint32_t(culprit) == idx || uint32_t(culprit) >= c.running_spec.size()) {
                        faults[in.id] = where(t, in) + ": " + c.running->why();
                    } else {
                        const Member& m = c.running_spec[uint32_t(culprit)];
                        faults[in.id] = where(t, in) + " is down with " +
                                        (m.plugin.name.empty() ? m.plugin.id : m.plugin.name);
                    }
                    continue;
                }
                if (c.running->restarting()) {
                    faults[in.id] = where(t, in) + ": restarting: " + c.running->why();
                    continue;
                }
            }
            if (!c.start_failed.empty() && member(c.failed_spec) != c.failed_spec.end()) {
                // M4 on #80: an edit whose new host failed while the old one
                // plays is said, on every insert of the chain the edit wanted.
                faults[in.id] = where(t, in) + ": " +
                                (c.running && !c.running->down() ? "the edited chain did not start, it plays as before: "
                                                                 : "") +
                                c.start_failed;
                continue;
            }
            // Running without its saved state: said while the document still
            // names the state that was not restored. A later save (a new
            // state) or none named clears it without a restart.
            const auto lost = c.state_lost.find(in.id);
            if (lost == c.state_lost.end() || !c.running || member(c.running_spec) == c.running_spec.end()) continue;
            const model::InsertMix* m = doc.mix.find_insert(in.id);
            if (m && m->state && *m->state == lost->second.ref)
                faults[in.id] = where(t, in) + ": its saved state was not restored (" + lost->second.why +
                                "); it runs with its defaults and its saved parameter values";
        }
    }
    faults_.swap(faults);
}

void PluginHosting::verify_plugin_files(const model::Snapshot& doc) {
    plugin_files_.open();
    const std::shared_ptr<const std::string> folder = session_.folder();
    if (!folder || folder->empty()) return;
    for (const auto& tp : strips(doc)) {
        for (const model::Insert& in : tp->inserts) {
            const model::InsertMix* m = doc.mix.find_insert(in.id);
            if (!m || !m->state || m->state->files.empty()) continue;
            const std::string why = plugin_files_.problem(*folder, m->state->files);
            // The chain's start reads the same verdict and loads the plugin
            // without the state, never with the file (ADR-0151 §2).
            if (!why.empty())
                hold(in.id, where(*tp, in) + ": its saved state will not be restored: a file it names, " + why +
                                ". Replace the session's Plugin Files from a good copy before relying on it");
        }
    }
}

}  // namespace sonora
