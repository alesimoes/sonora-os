// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/platform/process.h"
#include "sonora/plugin_client/host_supervisor.h"
#include "sonora/render_hosting.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

#include "sonora/insert_shape.h"
#include "sonora/model/insert_strips.h"
#include "sonora/plugin/host_control.h"

namespace sonora {

namespace pc = plugin::control;

namespace {

std::string plugin_name(const model::PluginRef& p) { return p.name.empty() ? p.id : p.name; }

std::string strip_name(const model::TrackEdit& t) {
    if (t.id == model::kMasterChain) return "Master";
    return t.name;
}

// The saved state of an insert, read and checked as a session open reads
// it. A state the live session would replace with defaults is refused
// here instead: the bounce would not be the mix the operator hears.
bool read_state(const std::string& dir, const model::StateRef& st, std::string& out, std::string& why) {
    const std::string path = dir + "/" + st.file;
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) {
        why = std::filesystem::exists(path, ec) ? "its saved state could not be read" : "its saved state is missing";
        return false;
    }
    if (size > pc::kMaxStateBytes) {
        why = "its saved state is over the " + std::to_string(pc::kMaxStateBytes >> 20) + " MiB a state may be";
        return false;
    }
    std::ifstream f(path, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    if (!f && size != 0) {
        why = "its saved state could not be read";
        return false;
    }
    if (!pc::state_matches(ss.str(), st.sha256)) {
        why = "its saved state does not match its checksum";
        return false;
    }
    out = ss.str();
    return true;
}

}  // namespace

RenderHosting::RenderHosting(const OfflineInsertsEnv& env, RenderHostFactory& factory, RenderTiming& timing)
    : env_(env), factory_(factory), timing_(timing) {}

bool RenderHosting::plan_chain(const model::TrackEdit& track, const model::Snapshot& snapshot,
                               const std::string& dir, Chain& chain, plugin_client::ChainSpec& spec,
                               std::string& error) {
    std::vector<const model::Insert*> active;
    for (const model::Insert& in : track.inserts)
        if (in.active) active.push_back(&in);
    std::sort(active.begin(), active.end(),
              [](const model::Insert* a, const model::Insert* b) { return a->slot < b->slot; });
    chain.track = track.id;
    chain.track_name = strip_name(track);
    spec.channels = track.channels;
    spec.session_dir = dir;
    // Reconfiguring values (a limiter's look-ahead, an EQ's phase mode) take
    // effect only at activation, and a host can hand them over only in a block.
    spec.load_flags = plugin::control::kLoadReactivate;
    // The live hosting's width walk (ADR-0367), so a bounce plays what the
    // session plays: each insert asked at its slot's width, a widening one
    // at its own channels.
    uint16_t w = track.channels;
    bool widened = false;
    for (const model::Insert* in : active) {
        const std::string name = plugin_name(in->plugin);
        const std::string where = "plug-in '" + name + "' on '" + chain.track_name + "'";
        const plugin::probe::Record* r = env_.record ? env_.record(render_host_id(in->plugin), w) : nullptr;
        if (r == nullptr || r->outcome == plugin::probe::Outcome::NotInstalled) {
            error = "offline bounce cannot start: " + where + " is not installed";
            return false;
        }
        const api::InsertShape shape = record_shape(*r);
        const api::WidthStep step = api::width_step(track.channels, w, widened, shape);
        if (step == api::WidthStep::Widen) {
            const uint16_t run = api::widening_run_channels(shape);
            if (run != w && env_.record) r = env_.record(render_host_id(in->plugin), run);
            if (r == nullptr) {
                error = "offline bounce cannot start: " + where + " is not installed";
                return false;
            }
            if (r->ok()) {
                widened = true;
                w = 2;
                spec.out_channels = 2;
                spec.widening_instance = uint32_t(spec.plugins.size()) + 1;
            }
        } else if (step == api::WidthStep::Refuse && r->ok()) {
            error = "offline bounce cannot start: " + where + " makes this mono track stereo, and an insert before "
                                                              "it already does";
            return false;
        }
        if (!r->ok()) {
            error = "offline bounce cannot start: " + where + " was refused: " + r->reason;
            return false;
        }
        std::vector<float> values;
        for (const plugin::probe::Param& p : r->params) values.push_back(p.default_value);
        const model::InsertMix* m = snapshot.mix.find_insert(in->id);
        if (m != nullptr) {
            for (const model::ParamValue& v : m->params) {
                for (std::size_t k = 0; k < r->params.size(); ++k)
                    if (r->params[k].key == v.key) values[k] = v.value;
            }
        }
        std::string state;
        if (m != nullptr && m->state) {
            std::string why;
            if (!read_state(dir, *m->state, state, why)) {
                error = "offline bounce cannot start: " + where + ": " + why;
                return false;
            }
        }
        spec.plugins.push_back(render_host_id(in->plugin));
        spec.param_counts.push_back(uint32_t(r->params.size()));
        spec.values.insert(spec.values.end(), values.begin(), values.end());
        spec.bypass.push_back(m != nullptr && m->bypass ? 1.f : 0.f);
        spec.states.push_back(std::move(state));
        // Only a track's chain is keyed (key_edges.cpp), with its own width.
        if (in->key_bus != 0 && track.id != model::kMasterChain && !track.playlists.empty()) spec.key_channels = w;
        chain.inserts.push_back(in->id);
        chain.names.push_back(name);
        chain.records.push_back(r);
    }
    return true;
}

bool RenderHosting::start(const model::Snapshot& snapshot, const std::string& session_dir, std::string& error) {
    std::error_code ec;
    const std::string dir = std::filesystem::absolute(session_dir, ec).lexically_normal().string();
    for (const auto& strip : model::insert_chain_strips(*snapshot.edit)) {
        const bool any = std::any_of(strip->inserts.begin(), strip->inserts.end(),
                                     [](const model::Insert& i) { return i.active; });
        if (!any) continue;
        Chain chain;
        plugin_client::ChainSpec spec;
        if (!plan_chain(*strip, snapshot, dir, chain, spec, error)) return false;
        chain.out_channels = uint16_t(spec.out_channels != 0 ? spec.out_channels : spec.channels);
        chain.key_channels = uint16_t(spec.key_channels);
        std::string why;
        chain.host = factory_.spawn(spec, why);
        if (!chain.host) {
            error = "offline bounce cannot start the plug-ins on '" + chain.track_name + "': " + why;
            return false;
        }
        chains_.push_back(std::move(chain));
    }
    return await_ready(error);
}

bool RenderHosting::await_ready(std::string& error) {
    const uint64_t start_ns = timing_.now_ns();
    std::vector<bool> ready(chains_.size(), false);
    for (std::size_t left = chains_.size(); left > 0;) {
        const uint64_t now_ns = timing_.now_ns();
        // One time base for the host's own checks (its pump's), the
        // timing's; the bound is counted from here.
        const uint64_t now_ms = now_ns / 1'000'000;
        const uint64_t waited_ms = (now_ns - start_ns) / 1'000'000;
        for (std::size_t i = 0; i < chains_.size(); ++i) {
            if (ready[i]) continue;
            Chain& c = chains_[i];
            std::string why;
            switch (c.host->poll_startup(now_ms, why)) {
                case RenderHost::Startup::Ready:
                    ready[i] = true;
                    --left;
                    c.latency = c.host->latency_frames();
                    c.latency_generation = c.host->header().latency_generation.load(std::memory_order_acquire);
                    break;
                case RenderHost::Startup::Failed:
                    error = "offline bounce cannot start the plug-ins on '" + c.track_name + "': " + why;
                    return false;
                case RenderHost::Startup::Starting:
                    if (waited_ms >= kReadyTimeoutMs) {
                        error = "offline bounce cannot start the plug-ins on '" + c.track_name +
                                "': not ready within " + std::to_string(kReadyTimeoutMs / 1000) + " s";
                        return false;
                    }
                    break;
            }
        }
        if (left == 0) break;
        // Any host's region moving ends the nap; 20 ms bounds it otherwise.
        for (std::size_t i = 0; i < chains_.size(); ++i) {
            if (ready[i]) continue;
            plugin::ChannelHeader& h = chains_[i].host->header();
            timing_.wait_change(h.done_word, h.done_word.load(std::memory_order_acquire), 20'000'000);
            break;
        }
    }
    return true;
}

std::vector<RenderHost*> RenderHosting::hosts() const {
    std::vector<RenderHost*> out;
    for (const Chain& c : chains_) out.push_back(c.host.get());
    return out;
}

const RenderHosting::Chain* RenderHosting::chain_of(model::Id track) const {
    for (const Chain& c : chains_)
        if (c.track == track) return &c;
    return nullptr;
}

void RenderHosting::resolve(const model::TrackEdit& track, uint32_t, ChainBinding& b) const {
    const Chain* c = chain_of(track.id);
    if (c == nullptr) return;   // no active insert: dry and aligned
    const uint32_t slot = uint32_t(c - chains_.data());
    b.channel_slot = slot;
    b.channel_generation = kRenderGeneration;
    // One store and one node state per chain: the session gathers the
    // chain's parameter lanes by store.
    b.param_store = slot;
    b.node_state = slot;
    b.latency_frames = c->latency;
    b.out_channels = c->out_channels;
    b.key_channels = c->key_channels;
}

bool RenderHosting::resolve_lane(const model::TrackEdit& track, model::Id insert, const std::string& key,
                                 LaneTarget& target) const {
    const Chain* c = chain_of(track.id);
    if (c == nullptr) return false;
    for (std::size_t i = 0; i < c->inserts.size(); ++i) {
        if (c->inserts[i] != insert) continue;
        const auto& params = c->records[i]->params;
        for (std::size_t k = 0; k < params.size(); ++k) {
            if (params[k].key != key) continue;
            target.instance = uint32_t(i);
            target.param = uint32_t(k);
            target.min = params[k].min;
            target.max = params[k].max;
            target.stepped = params[k].steps != 0;
            return true;
        }
        return false;
    }
    return false;
}

bool RenderHosting::check(uint64_t now_ms, std::string& error) {
    for (Chain& c : chains_) {
        std::string why;
        if (!c.host->pump(now_ms, why)) {
            error = "offline bounce stopped: the plug-ins on '" + c.track_name + "' broke the host protocol (" + why +
                    "); nothing was kept";
            return false;
        }
        plugin::ChannelHeader& h = c.host->header();
        if (h.latency_generation.load(std::memory_order_acquire) != c.latency_generation) {
            const int32_t at = plugin::checked_instance(h.current_instance.load(std::memory_order_relaxed),
                                                        uint32_t(c.names.size()));
            error = "offline bounce stopped: " + who(c, at) + " changed its latency during the bounce; nothing was kept";
            return false;
        }
    }
    return true;
}

std::string RenderHosting::who(const Chain& c, int32_t instance) const {
    if (instance >= 0 && std::size_t(instance) < c.names.size())
        return "plug-in '" + c.names[std::size_t(instance)] + "' on track '" + c.track_name + "'";
    if (c.names.size() == 1) return "plug-in '" + c.names[0] + "' on track '" + c.track_name + "'";
    std::string all;
    for (const std::string& n : c.names) all += (all.empty() ? "" : ", ") + n;
    return "the plug-ins on track '" + c.track_name + "' (" + all + ")";
}

std::string RenderHosting::describe(const RenderChainRunner::Failure& f) const {
    if (f.slot >= chains_.size()) return "offline bounce stopped: a plug-in chain failed; nothing was kept";
    const Chain& c = chains_[f.slot];
    const std::string w = who(c, f.instance);
    using F = RenderChainRunner::Fault;
    switch (f.fault) {
        case F::Timeout:
            return "offline bounce stopped: " + w + " did not answer for " +
                   std::to_string(RenderChainRunner::kBlockTimeoutNs / 1'000'000'000ull) + " s; nothing was kept";
        case F::Exited:
            return "offline bounce stopped: " + w + " stopped (its host " + f.detail + "); nothing was kept";
        case F::Faulted:
            return "offline bounce stopped: " + w + " faulted; nothing was kept";
        case F::NotIdle:
        case F::Shape:
        case F::None:
            break;
    }
    return "offline bounce stopped: " + w + " was given a block it could not take; nothing was kept";
}

}  // namespace sonora
