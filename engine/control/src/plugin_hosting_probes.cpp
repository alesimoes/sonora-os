// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginHosting: the probes a chain start waits for, and the chain the
// document asks of a strip.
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

// ---- probes: the scan worker's (amendment of 2026-10-19, item 3)

PluginHosting::Probe* PluginHosting::probe_for(const model::PluginRef& plugin, uint16_t channels) {
    const std::string id = host_id(plugin);
    auto& p = probes_[{id, channels}];
    if (!p) {
        p = std::make_unique<Probe>();
        p->id = id;
        p->channels = channels;
        const pc::Format f = plugin.format == model::PluginFormat::Vst3 ? pc::Format::Vst3 : pc::Format::Lv2;
        if (!pc::valid_plugin_id(f, plugin.id)) {
            p->state = Probe::State::Refused;
            p->reason = "not a plugin id";
        } else if (const plugin::probe::Record* r = scanner_.catalog()->find(id, channels)) {
            // Scanned already, this run or an earlier one: no probe.
            p->take(*r);
        }
    }
    return p.get();
}

void PluginHosting::start_probes() {
    for (auto& [key, p] : probes_) {
        if (p->state != Probe::State::Queued) continue;
        // Deduplicated in the worker with any probe queued or running for
        // the same key, and run ahead of its scan.
        scanner_.probe(p->id, p->channels);
        p->state = Probe::State::Running;
    }
}

bool PluginHosting::poll_probes() {
    bool finished = false;
    const auto& catalog = scanner_.catalog();
    if (catalog->serial != catalog_serial_) {
        // A rescan can change a plugin under the same id (an upgrade, a
        // bundle replaced): the answer taken from its old record is dropped
        // and taken again from the new one, or asked of the worker when the
        // catalog no longer has it. Running chains are not touched: each
        // keeps the table its host loaded until its next start.
        catalog_serial_ = catalog->serial;
        for (auto it = probes_.begin(); it != probes_.end();) {
            const Probe& p = *it->second;
            const plugin::probe::Record* r = p.record.empty() ? nullptr : catalog->find(p.id, p.channels);
            if (p.record.empty() || (r && plugin::probe::encode(*r) == p.record)) {
                ++it;
                continue;
            }
            it = probes_.erase(it);
            ++answers_dropped_;
            finished = true;
        }
    }
    for (auto& [key, p] : probes_) {
        if (p->state != Probe::State::Running) continue;
        const plugin::probe::Record* r = catalog->find(p->id, p->channels);
        if (!r) continue;
        p->take(*r);
        finished = true;
    }
    return finished;
}

std::vector<PluginHosting::Member> PluginHosting::document_members(const model::TrackEdit& track) {
    std::vector<const model::Insert*> active;
    for (const model::Insert& in : track.inserts)
        if (in.active) active.push_back(&in);
    std::sort(active.begin(), active.end(), [](const model::Insert* a, const model::Insert* b) { return a->slot < b->slot; });
    std::vector<Member> out;
    for (const model::Insert* in : active) out.push_back({in->id, in->plugin});
    return out;
}

bool PluginHosting::probe_answer_for_test(const std::string& host_id, std::vector<std::string>& keys) const {
    for (auto it = probes_.lower_bound({host_id, 0}); it != probes_.end() && it->first.first == host_id; ++it) {
        if (it->second->state != Probe::State::Ok) continue;
        keys = it->second->keys;
        return true;
    }
    return false;
}

// ---- the document

// The chain walked insert by insert at its running width (ADR-0367,
// api/chain_width.h): each probe is asked at the width its slot runs at, a
// widening insert at its own channels, and a refused or missing insert
// leaves the width as it was. A probe still running ends the walk: what
// follows depends on its answer.
bool PluginHosting::desired_spec(const model::TrackEdit& track, const model::Snapshot& doc, Chain& c) {
    (void)doc;
    c.missing.clear();
    c.refused.clear();
    c.run_channels.clear();
    c.widening = 0;
    std::vector<const model::Insert*> active;
    for (const model::Insert& in : track.inserts)
        if (in.active) active.push_back(&in);
    std::sort(active.begin(), active.end(), [](const model::Insert* a, const model::Insert* b) { return a->slot < b->slot; });
    const auto pending = [](const Probe* p) {
        return p->state == Probe::State::Queued || p->state == Probe::State::Running;
    };
    uint16_t w = track.channels;
    for (const model::Insert* in : active) {
        Probe* p = probe_for(in->plugin, w);
        if (pending(p)) return false;
        if (p->state == Probe::State::Missing) {
            c.missing[in->id] = where(track, *in) + " is not installed";
            continue;
        }
        const api::WidthStep step = api::width_step(track.channels, w, c.widening != 0, p->shape);
        if (step == api::WidthStep::Refuse && p->state == Probe::State::Ok) {
            c.refused[in->id] = where(track, *in) + " makes this mono track stereo, and an insert before it already "
                                                    "does; one insert per chain widens a mono track";
            continue;
        }
        uint16_t run = w;
        if (step == api::WidthStep::Widen) {
            run = api::widening_run_channels(p->shape);
            if (run != w) p = probe_for(in->plugin, run);
            if (pending(p)) return false;
        }
        if (p->state == Probe::State::Refused) {
            c.refused[in->id] = where(track, *in) + " was refused: " + p->reason;
            continue;
        }
        if (p->state != Probe::State::Ok) continue;
        if (auto it = c.host_refused.find(in->id); it != c.host_refused.end()) {
            c.refused[in->id] = it->second;
            continue;
        }
        c.run_channels[in->id] = run;
        if (step == api::WidthStep::Widen) {
            c.widening = in->id;
            w = 2;
        }
    }
    c.out_channels = w;
    return true;
}

uint16_t PluginHosting::run_channels_of(const Chain& c, model::Id insert) {
    const auto it = c.run_channels.find(insert);
    return it == c.run_channels.end() ? c.channels : it->second;
}

}  // namespace sonora
