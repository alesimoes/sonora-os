// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginHosting's own types and helpers, shared by its source files
// (plugin_hosting*.cpp). Private to engine/control.
#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "plugin_reconfigure.h"
#include "sonora/insert_shape.h"
#include "sonora/model/insert_strips.h"
#include "sonora/model/model.h"
#include "sonora/plugin/host_control.h"
#include "sonora/plugin/probe_record.h"
#include "sonora/plugin_client/host_supervisor.h"
#include "sonora/plugin_hosting.h"

namespace sonora {

namespace pc = plugin::control;

using plugin_client::SupervisedChain;

inline namespace hosting_detail {

constexpr uint32_t kNone = 0xFFFFFFFFu;

inline std::string slot_letter(uint8_t slot) { return std::string(1, static_cast<char>('A' + slot)); }

inline std::string where(const model::TrackEdit& t, const model::Insert& in) {
    return (in.plugin.name.empty() ? in.plugin.id : in.plugin.name) + " (" + t.name + ", slot " +
           slot_letter(in.slot) + ")";
}

// The id the host takes: an LV2 URI, or "vst3:" and the class id.
inline std::string host_id(const model::PluginRef& p) {
    return p.format == model::PluginFormat::Vst3 ? "vst3:" + p.id : p.id;
}

inline uint64_t steady_ms() {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}

inline bool insert_in(const model::Snapshot& doc, model::Id insert) {
    model::StripInsertAt at;
    return model::find_strip_insert(*doc.edit, insert, at);
}

// The reconfiguring values a chain's host was activated with, in insert order
// (plugin_hosting_reconfigure.cpp).
std::vector<float> prepared_values(const std::map<model::Id, std::vector<PreparedValue>>& prepared);

}  // namespace hosting_detail

// ---- what the scan says of one plugin at one channel count

struct PluginHosting::Probe {
    // Queued: not yet asked of the scan worker; Running: asked, no answer
    // in its catalog yet.
    enum class State { Queued, Running, Ok, Missing, Refused };
    std::string id;  // host_id()
    uint16_t channels = 1;
    State state = State::Queued;
    std::vector<std::string> keys;  // dense order
    std::vector<float> defaults;
    // Dense indices of the parameters the plug-in reads only when activated.
    std::vector<uint32_t> reconfigures;
    std::string reason;
    // The record this answer was taken from, encoded: a catalog whose record
    // for the key differs, or has none, makes it stale. Empty when the
    // answer is not the worker's (a malformed id).
    std::string record;

    // The worker's record, as the chain needs it. A Blocked plugin (its
    // probe crashed or hung, §4) is refused for the chain, as before.
    // Its ports and its descriptor's widen hint (ADR-0367), read once per
    // answer, refused ones included: a stereo plug-in refused on one channel
    // is still the one that may widen it.
    api::InsertShape shape;

    void take(const plugin::probe::Record& r) {
        record = plugin::probe::encode(r);
        shape = record_shape(r);
        keys.clear();
        defaults.clear();
        reconfigures.clear();
        reason.clear();
        switch (r.outcome) {
            case plugin::probe::Outcome::Ok:
                for (const plugin::probe::Param& p : r.params) {
                    keys.push_back(p.key);
                    defaults.push_back(p.default_value);
                }
                reconfigures = reconfiguring_params(bundle_descriptor(r.bundle, r.format == "vst3"), r.params);
                state = State::Ok;
                return;
            case plugin::probe::Outcome::NotInstalled:
                state = State::Missing;
                reason = "not installed";
                return;
            case plugin::probe::Outcome::Refused:
            case plugin::probe::Outcome::Blocked:
                state = State::Refused;
                reason = r.reason.empty() ? "refused" : r.reason;
                return;
        }
    }
};

struct PluginHosting::Member {
    model::Id insert = 0;
    model::PluginRef plugin;
    // The channels it runs at in the chain (ADR-0367); 0 in a document's
    // list, which says nothing of widths.
    uint16_t channels = 0;
    bool operator==(const Member& o) const {
        return insert == o.insert && plugin == o.plugin && channels == o.channels;
    }
};

struct PluginHosting::Chain {
    model::Id track = 0;
    uint16_t channels = 1;
    // Excluded instances and why (changes B and C), by insert id.
    std::map<model::Id, std::string> missing;
    std::map<model::Id, std::string> refused;
    // Refusals a host reported (by Down with refused()), kept until the
    // document changes that insert or the operator retries.
    std::map<model::Id, std::string> host_refused;
    // ADR-0367, as desired_spec() last walked the chain: the channels each
    // insert runs at, the insert that widens it (0: none) and what the chain
    // leaves.
    std::map<model::Id, uint16_t> run_channels;
    model::Id widening = 0;
    uint16_t out_channels = 1;

    std::unique_ptr<SupervisedChain> running;
    uint32_t store = kNone, node = kNone;
    std::vector<Member> running_spec;
    // Every active insert the document had when the running chain's spec
    // was chosen, excluded ones included. While the document still says
    // exactly this, the running chain stands whatever the probe answers say
    // now: a rescan that loses or blocks one of its plugins must not touch
    // it (ADR-0012), and the new answer applies at its next start.
    std::vector<Member> running_doc;

    std::unique_ptr<SupervisedChain> pending;
    uint32_t pstore = kNone, pnode = kNone;
    std::vector<Member> pending_spec;
    std::vector<Member> pending_doc;
    // What start_pending seeded the pending store with, by insert: the
    // document's values then. On Swapped it is what the store holds, so
    // what the document changed meanwhile is posted (B2 on #80).
    std::map<model::Id, model::InsertMix> pending_seeded;

    // ADR-0237, amendment of 2026-12-27. The reconfiguring values each host
    // was activated with, by insert; the document's differing from the
    // running one's is what re-creates the chain.
    std::map<model::Id, std::vector<PreparedValue>> prepared;
    std::map<model::Id, std::vector<PreparedValue>> pending_prepared;
    ReconfigureGate gate;
    // `pending` is the running chain re-created, not an edit's.
    bool reconfiguring = false;
    // The states read from the running host for it: the flush out (0: none)
    // and, once answered, what it read.
    uint64_t capture = 0;
    std::optional<Flush> captured;
    // Inserts holding a notice that their new setting could not be applied.
    std::set<model::Id> reconfigure_held;
    // Values set by set_param() the document does not have yet (a drag still
    // running): the next host is given them too.
    std::map<std::pair<model::Id, std::string>, float> live;
    // A start that crashed, timed out or could not get a store, and the
    // spec it was for: not started again until the document wants another
    // spec (a session opened starts every chain again).
    std::string start_failed;
    std::vector<Member> failed_spec;

    bool opened = false;      // started with the session: silent until Ready
    bool ever_ready = false;
    bool nothing_to_run = false;  // every instance missing or refused
    bool restart_swapped = false;
    uint64_t restart_retire_epoch = 0;

    // The first plan built with the running store (0: none yet), and
    // whether resolve() named the store in the plan being built.
    uint64_t store_epoch = 0;
    bool named = false;
    // The channel the running chain replaced by an edit (kNone: none): the
    // plans built name it as the previous binding, so the audio thread can
    // play it into the new one, until the first plan with the running
    // store has played a few blocks (ADR-0012, amendment of 2026-11-29).
    uint32_t prev_slot = kNone;
    uint32_t prev_generation = 0;
    bool prev_named = false;     // resolve() named it in the plan being built
    uint64_t prev_blocks = 0;    // blocks begun when that plan was first seen playing
    uint64_t prev_ms = 0;        // and when; 0: not seen yet
    uint32_t prev_warm_frames = 0;  // what the bridge waits before it crossfades
    // Values wait for store_epoch: post_values again once it is known.
    bool need_post = false;

    // The values last given to the running chain's store, by insert.
    std::map<model::Id, model::InsertMix> posted;
    // Changes for the running store the session refused, or that wait for
    // its first plan: (instance, param) -> the newest value.
    std::map<std::pair<uint32_t, uint32_t>, float> retry;
    // ADR-0087 §4: the one insert a render leaves playing (0: no override),
    // and the inserts whose bypass in the running store is the override's,
    // not the document's.
    model::Id solo = 0;
    std::set<model::Id> solo_posted;

    // Gestures the running host has open: the last value touched, by
    // (instance, param), with what the document needs to record it.
    struct Touch {
        model::Id insert = 0;
        bool bypass = false;
        std::string key;
        float value = 0.f;
    };
    std::map<std::pair<uint32_t, uint32_t>, Touch> open_touches;

    // Saved states not restored (ADR-0012 §6.2): the plugin runs with its
    // defaults plus its params, and the operator is told. By insert, with
    // the state the document named then: the fault stands while it still
    // names that one. The pending start's become the running chain's at
    // its swap, with whatever its host's Loaded refused.
    struct LostState {
        model::StateRef ref;
        std::string why;
    };
    std::map<model::Id, LostState> state_lost;
    std::map<model::Id, LostState> pending_state_lost;

    // Inserts already told, this run, that their worker refused messages
    // (ADR-0012 change G, as for non-finite output): one Notice per run.
    // A run is one build of the chain; a restart of it is the same run.
    std::set<model::Id> work_noticed;
    // The same for touches of a parameter the session cannot record, per
    // insert, and for touches lost on the way, per chain (the host's touch
    // queue is the chain's, not one plugin's).
    std::set<model::Id> unmapped_noticed;
    // The same for path calls the host refused (Fault{Plugin} with a count).
    std::set<model::Id> paths_noticed;
    bool lost_noticed = false;
};

}  // namespace sonora
