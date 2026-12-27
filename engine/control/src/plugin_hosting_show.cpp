// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginHosting: the document shown, which starts, keeps or drops each
// strip's chain.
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

void PluginHosting::start_pending(Chain& c, const model::Snapshot& doc, const std::vector<Member>& want,
                                  const std::map<model::Id, std::string>* live_states) {
    const model::TrackEdit* track = nullptr;
    for (const auto& t : strips(doc))
        if (t->id == c.track) track = t.get();
    if (!track) return;
    std::vector<Member> spec_members;
    std::map<model::Id, model::InsertMix> seeded;
    std::map<model::Id, Chain::LostState> lost;
    std::map<model::Id, std::vector<PreparedValue>> prepared;
    plugin_client::ChainSpec spec;
    spec.channels = track->channels;
    // The folder the saved states' files resolve under (ADR-0029 §6).
    spec.session_dir = session_dir();
    // The saved look-ahead, phase mode or quality takes effect (render_hosting.cpp).
    spec.load_flags = pc::kLoadReactivate;
    if (live_states) spec.settle_frames = reconfigure_settle_frames(config_.sample_rate);
    std::vector<const model::Insert*> active;
    for (const model::Insert& in : track->inserts)
        if (in.active && !c.missing.count(in.id) && !c.refused.count(in.id)) active.push_back(&in);
    std::sort(active.begin(), active.end(), [](const model::Insert* a, const model::Insert* b) { return a->slot < b->slot; });
    for (const model::Insert* in : active) {
        Probe* p = probe_for(in->plugin, run_channels_of(c, in->id));
        // ADR-0367: the one insert that makes a mono chain stereo.
        if (in->id == c.widening) {
            spec.out_channels = 2;
            spec.widening_instance = uint32_t(spec.plugins.size()) + 1;
        }
        spec.plugins.push_back(host_id(in->plugin));
        spec.param_counts.push_back(uint32_t(p->keys.size()));
        // §5.1: seeded from the scan's defaults, then the document's values
        // by stable key, so the host instantiates with them.
        std::vector<float> values = p->defaults;
        const model::InsertMix* m = doc.mix.find_insert(in->id);
        if (m) {
            for (const model::ParamValue& v : m->params) {
                const auto k = std::find(p->keys.begin(), p->keys.end(), v.key);
                if (k != p->keys.end()) values[std::size_t(k - p->keys.begin())] = v.value;
            }
        }
        std::vector<PreparedValue>& read_at_start = prepared[in->id];
        for (const uint32_t k : p->reconfigures) read_at_start.push_back({p->keys[k], p->defaults[k], values[k]});
        spec.values.insert(spec.values.end(), values.begin(), values.end());
        spec.bypass.push_back(m && m->bypass ? 1.f : 0.f);
        std::string state;
        if (live_states) {
            // The running instance's own, newer than the document's. A saved
            // state it runs without is still not restored.
            if (const auto s = live_states->find(in->id); s != live_states->end()) state = s->second;
            if (const auto l = c.state_lost.find(in->id); l != c.state_lost.end()) lost[in->id] = l->second;
        } else if (m && m->state) {
            // The last state saved (§6.1), restored in Load; a file that is
            // gone or does not match loads the plugin with defaults plus its
            // params, as at open. Sized first: a file past one state's cap
            // is not one, and reading it would stall the control loop.
            // Each way it fails is said (BACKLOG Track 4 item 8).
            const std::string path = *session_.folder() + "/" + m->state->file;
            std::error_code ec;
            const auto size = std::filesystem::file_size(path, ec);
            std::string why;
            if (ec) {
                why = std::filesystem::exists(path, ec) ? "its file could not be read" : "its file is missing";
            } else if (size > pc::kMaxStateBytes) {
                why = "its file is " + std::to_string(size) + " bytes, over the " +
                      std::to_string(pc::kMaxStateBytes >> 20) + " MiB a plugin state may be";
            } else {
                std::ifstream f(path, std::ios::binary);
                std::ostringstream ss;
                ss << f.rdbuf();
                if (!f && size != 0) why = "its file could not be read";
                else if (!pc::state_matches(ss.str(), m->state->sha256)) why = "its file does not match its checksum";
                else state = ss.str();
            }
            if (why.empty()) {
                // Hashed when the session opened (verify_plugin_files), so a
                // restart during a take reads no sample library again.
                const std::string file_why = plugin_files_.problem(*session_.folder(), m->state->files);
                if (!file_why.empty()) {
                    why = "a file it names: " + file_why;
                    state.clear();
                }
            }
            if (!why.empty()) lost[in->id] = Chain::LostState{*m->state, std::move(why)};
        }
        spec.states.push_back(std::move(state));
        spec.scratch_dirs.push_back(scratch_for(in->id, where(*track, *in)));
        spec_members.push_back({in->id, in->plugin, run_channels_of(c, in->id)});
        seeded[in->id] = m ? *m : model::InsertMix{in->id, false, {}, {}};
    }
    abandon_pending(c);
    if (spec_members.empty()) return;
    c.pending_state_lost = std::move(lost);
    c.pending_prepared = std::move(prepared);
    c.pstore = take_store();
    c.pnode = take_node();
    if (c.pstore == kNone || c.pnode == kNone) {
        retire(nullptr, c.pstore, c.pnode);
        c.pstore = c.pnode = kNone;
        c.start_failed = "no parameter store left for this chain";
        c.failed_spec = want;
        return;
    }
    c.pending = std::make_unique<SupervisedChain>(*supervisor_, std::move(spec), c.pstore, c.pnode);
    c.pending_spec = std::move(spec_members);
    c.pending_doc = document_members(*track);
    c.pending_seeded = std::move(seeded);
    std::string error;
    if (c.pending->begin(error)) return;
    // Not even spawned. A state over its cap is that instance's refusal
    // (change C: shown, the rest started again); anything else is a failed
    // start, not tried again for this spec.
    const int32_t r = c.pending->refused() ? c.pending->refused_instance() : -1;
    if (r >= 0 && uint32_t(r) < c.pending_spec.size()) {
        const Member& m = c.pending_spec[uint32_t(r)];
        c.host_refused[m.insert] = (m.plugin.name.empty() ? m.plugin.id : m.plugin.name) + " was refused: " + error;
        reshow_ = true;
    } else {
        c.start_failed = error;
        c.failed_spec = want;
    }
    abandon_pending(c);
}

void PluginHosting::show(const model::Snapshot& doc, bool opened) {
    shown_ = doc;
    if (editor_link_) editor_link_->editor_document(doc, opened);
    if (opened) {
        // A session opened, even the one already open (B3 on #80): ids are
        // per session, so no host of the document it replaces is kept, and
        // every chain starts from its saved state, silent until Ready (item
        // 1). The old hosts play until the first plan without them and
        // leave by epoch; their open gestures belong to the old document.
        for (auto& [track, c] : chains_) drop_chain(*c);
        chains_.clear();
        // The new session's strips are its own: none is played out.
        tails_.clear();
        for (Retiring& r : retiring_) r.tail_of = 0;
        loading_total_ = 0;
        // Keyed by insert id too: the new document's insert of the same id
        // is another insert, with nothing refused yet (#115 review).
        work_refused_.clear();
        param_unmapped_.clear();
        touches_lost_.clear();
        notices_.clear();
        // Held notices are the session's, by insert id: none of the last
        // one's is replayed to an interface attaching to this one. The run's
        // own (key 0) stays.
        for (auto it = held_.begin(); it != held_.end();) it = it->first != 0 ? held_.erase(it) : std::next(it);
        // The new session's insert ids are its own: their scratch folders
        // are new ones, never the last session's files.
        ++session_serial_;
        scratch_failed_.clear();
    }
    follow_session_dir();
    // An insert the document no longer has keeps no held notice.
    for (auto it = held_.begin(); it != held_.end();)
        it = it->first != 0 && !insert_in(doc, it->first) ? held_.erase(it) : std::next(it);
    if (opened) verify_plugin_files(doc);
    std::set<model::Id> seen;
    for (const auto& tp : strips(doc)) {
        const model::TrackEdit& t = *tp;
        const bool any_active =
            std::any_of(t.inserts.begin(), t.inserts.end(), [](const model::Insert& in) { return in.active; });
        if (!any_active) continue;
        seen.insert(t.id);
        auto& slot = chains_[t.id];
        if (!slot) {
            slot = std::make_unique<Chain>();
            slot->track = t.id;
            slot->opened = opened;
            if (opened) ++loading_total_;
        }
        Chain& c = *slot;
        c.channels = t.channels;
        // A refusal a host reported stands until the document changes that
        // insert (change C); an insert gone from the chain forgets it.
        for (auto it = c.host_refused.begin(); it != c.host_refused.end();) {
            const bool still = std::any_of(t.inserts.begin(), t.inserts.end(),
                                           [&](const model::Insert& in) { return in.id == it->first && in.active; });
            it = still ? std::next(it) : c.host_refused.erase(it);
        }
        if (!ok_) continue;
        // The running chain follows the document for the inserts it has,
        // whatever starts beside it, and while a probe runs too.
        post_values(c, doc);
        if (c.running && !c.running->down() && !c.running_doc.empty() && c.running_doc == document_members(t)) {
            // The document still describes the running chain: it stands,
            // whatever a rescan made of its plugins since (code-reviewer on
            // #104). Answers dropped meanwhile are asked again, for its next
            // start; a start the document no longer wants is abandoned
            // (change H).
            // The same chain re-created for a setting is still wanted:
            // follow_reconfigure() judges it against the new values.
            for (const Member& m : c.running_doc) probe_for(m.plugin, t.channels);
            if (!c.reconfiguring) abandon_pending(c);
            c.start_failed.clear();
            c.failed_spec.clear();
            continue;
        }
        if (!desired_spec(t, doc, c)) continue;  // a probe still runs
        std::vector<Member> want;
        std::vector<const model::Insert*> active;
        for (const model::Insert& in : t.inserts)
            if (in.active && !c.missing.count(in.id) && !c.refused.count(in.id)) active.push_back(&in);
        std::sort(active.begin(), active.end(), [](const model::Insert* a, const model::Insert* b) { return a->slot < b->slot; });
        for (const model::Insert* in : active) want.push_back({in->id, in->plugin, run_channels_of(c, in->id)});
        c.nothing_to_run = want.empty();
        if (want.empty()) {
            // No instance left: no chain, dry, its faults shown (change B).
            close_gestures(c, doc, deferred_ops_);
            drop_chain(c, true);
            c.start_failed.clear();
            c.failed_spec.clear();
            continue;
        }
        const bool running_matches = c.running && !c.running->down() && c.running_spec == want;
        if (running_matches) {
            // An edit undone before its new host was Ready: that start is
            // abandoned, the old binding never stopped (change H).
            if (!c.reconfiguring) abandon_pending(c);
            c.start_failed.clear();
            c.failed_spec.clear();
            continue;
        }
        if (c.pending && c.pending_spec == want) continue;
        // Down after its restarts (§5.3) stays down, silent at its last
        // latency, until the document wants another chain: never respawned
        // by the next document change.
        if (c.running && c.running->down() && c.running_spec == want) continue;
        // A start that failed for this very spec is not tried again on
        // every document change or probe (M4 on #80): its fault stands until
        // the document wants another spec.
        if (!c.start_failed.empty() && c.failed_spec == want) continue;
        c.start_failed.clear();
        c.failed_spec.clear();
        start_pending(c, doc, want);
    }
    // Tracks with no active insert left, or gone: their chains leave by
    // epoch.
    for (auto it = chains_.begin(); it != chains_.end();) {
        if (seen.count(it->first)) {
            ++it;
            continue;
        }
        Chain& c = *it->second;
        close_gestures(c, doc, deferred_ops_);
        // A strip still in the document names the tail in the next
        // build; one that is gone never does, and built() lets it go.
        drop_chain(c, true);
        it = chains_.erase(it);
    }
    recompute_faults(doc);
}

bool PluginHosting::retry(const model::Snapshot& doc, std::size_t strip, std::string& why) {
    const auto all = strips(doc);
    const auto chain = strip < all.size() ? chains_.find(all[strip]->id) : chains_.end();
    if (chain == chains_.end()) {
        why = "this track has no plug-in chain to start again";
        return false;
    }
    const model::TrackEdit& t = *all[strip];
    Chain& c = *chain->second;
    // At every width it was asked at: a widening insert's own is not the
    // track's (ADR-0367).
    for (const model::Insert& in : t.inserts) {
        if (!in.active) continue;
        const std::string id = host_id(in.plugin);
        for (auto p = probes_.lower_bound({id, 0}); p != probes_.end() && p->first.first == id; ++p)
            if (p->second->state == Probe::State::Refused) scanner_.forget(id, p->first.second);
    }
    c.host_refused.clear();
    c.start_failed.clear();
    c.failed_spec.clear();
    if (c.running && c.running->down()) {
        close_gestures(c, doc, deferred_ops_);
        drop_chain(c);
    }
    return true;
}

}  // namespace sonora
