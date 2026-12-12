// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginHosting: the probes a chain start waits for, and the chain the
// document asks of a strip.
#include "sonora/plugin_hosting.h"
#include "plugin_hosting_internal.h"
#include "sonora/chain_width_walk.h"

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
    // The shared walk (chain_width_walk.h); an insert a host refused is out
    // of the chain as a refused probe would be, and widens nothing.
    const WidthWalk walk = walk_chain_width(track.channels, active, [&](const model::Insert& in, uint16_t w) {
        const Probe* p = probe_for(in.plugin, w);
        WalkProbe out;
        out.shape = p->shape;
        out.reason = p->reason;
        switch (p->state) {
            case Probe::State::Queued:
            case Probe::State::Running: out.state = WalkProbe::State::Pending; break;
            case Probe::State::Missing: out.state = WalkProbe::State::Missing; break;
            case Probe::State::Refused: out.state = WalkProbe::State::Refused; break;
            case Probe::State::Ok:
                out.state = c.host_refused.count(in.id) != 0 ? WalkProbe::State::Refused : WalkProbe::State::Ok;
                break;
        }
        return out;
    });
    if (!walk.complete) return false;
    for (const WalkStep& st : walk.steps) {
        const model::Insert* in = *std::find_if(active.begin(), active.end(),
                                                [&](const model::Insert* i) { return i->id == st.insert; });
        if (st.outcome == WalkStep::Outcome::Run) {
            c.run_channels[st.insert] = st.channels;
        } else if (st.outcome == WalkStep::Outcome::Missing) {
            c.missing[st.insert] = where(track, *in) + " is not installed";
        } else if (const auto h = c.host_refused.find(st.insert);
                   st.outcome == WalkStep::Outcome::Refused && h != c.host_refused.end()) {
            c.refused[st.insert] = h->second;
        } else {
            c.refused[st.insert] = walk_refusal(st, where(track, *in));
        }
    }
    c.widening = walk.widening;
    c.out_channels = walk.out_channels;
    return true;
}

uint16_t PluginHosting::run_channels_of(const Chain& c, model::Id insert) {
    const auto it = c.run_channels.find(insert);
    return it == c.run_channels.end() ? c.channels : it->second;
}

}  // namespace sonora
