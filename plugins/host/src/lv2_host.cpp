// SPDX-License-Identifier: GPL-3.0-or-later
#include "lv2_host.h"

#include "loader.h"
#include "lv2_worker.h"
#include "state_paths.h"

#include "sonora/plugin/protocol.h"

#include <lv2/atom/atom.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/core/lv2.h>
#include <lv2/options/options.h>
#include <lv2/parameters/parameters.h>
#include <lv2/port-props/port-props.h>
#include <lv2/state/state.h>
#include <lv2/units/units.h>
#include <lv2/worker/worker.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <system_error>

#include <unistd.h>

namespace sonora::plugin_host {

using plugin::Refusal;

namespace {

// Atom port buffers. LSP and x42 plugins use them for UI notifications; we
// have no UI yet, so inputs are always an empty sequence.
constexpr std::size_t kAtomBytes = 8192;

std::string node_string(const LilvNode* n) {
    return n ? std::string(lilv_node_as_string(n)) : std::string();
}

}  // namespace

// ---------------------------------------------------------------------------
// World

Lv2World::Lv2World() : world_(lilv_world_new()) {
    lilv_world_load_all(world_);
    n.audio = lilv_new_uri(world_, LV2_CORE__AudioPort);
    n.control = lilv_new_uri(world_, LV2_CORE__ControlPort);
    n.atom = lilv_new_uri(world_, LV2_ATOM__AtomPort);
    n.cv = lilv_new_uri(world_, LV2_CORE__CVPort);
    n.input = lilv_new_uri(world_, LV2_CORE__InputPort);
    n.output = lilv_new_uri(world_, LV2_CORE__OutputPort);
    n.optional = lilv_new_uri(world_, LV2_CORE__connectionOptional);
    n.reports_latency = lilv_new_uri(world_, LV2_CORE__reportsLatency);
    n.latency_designation = lilv_new_uri(world_, LV2_CORE__latency);
    n.enabled_designation = lilv_new_uri(world_, LV2_CORE__enabled);
    // lv2:isSideChain is defined in lv2core.ttl, but lv2/core/lv2.h (1.18.10
    // on trixie) has no macro for it, so the URI is spelled out.
    n.sidechain = lilv_new_uri(world_, LV2_CORE_PREFIX "isSideChain");
    n.toggled = lilv_new_uri(world_, LV2_CORE__toggled);
    n.enumeration = lilv_new_uri(world_, LV2_CORE__enumeration);
    n.integer = lilv_new_uri(world_, LV2_CORE__integer);
    n.logarithmic = lilv_new_uri(world_, LV2_PORT_PROPS__logarithmic);
    n.not_automatic = lilv_new_uri(world_, LV2_PORT_PROPS__notAutomatic);
    n.unit = lilv_new_uri(world_, LV2_UNITS__unit);
    n.unit_symbol = lilv_new_uri(world_, LV2_UNITS__symbol);
    n.minor_version = lilv_new_uri(world_, LV2_CORE__minorVersion);
    n.micro_version = lilv_new_uri(world_, LV2_CORE__microVersion);
    n.worker_schedule = lilv_new_uri(world_, LV2_WORKER__schedule);
}

Lv2World::~Lv2World() {
    for (LilvNode* node : {n.audio, n.control, n.atom, n.cv, n.input, n.output, n.optional,
                           n.reports_latency, n.latency_designation, n.enabled_designation, n.sidechain,
                           n.toggled, n.enumeration, n.integer, n.logarithmic, n.not_automatic, n.unit,
                           n.unit_symbol, n.minor_version, n.micro_version, n.worker_schedule})
        lilv_node_free(node);
    lilv_world_free(world_);
}

bool Lv2World::load_bundle(const std::string& dir, std::string& error) {
    // A bundle URI must be absolute and end in '/'; lilv_new_file_uri does
    // the percent-escaping a hand-built "file://" + path gets wrong.
    std::error_code ec;
    std::string path = std::filesystem::absolute(dir, ec).lexically_normal().string();
    if (ec || path.empty()) {
        error = "not a bundle path: " + dir;
        return false;
    }
    if (path.back() != '/') path += '/';
    LilvNode* node = lilv_new_file_uri(world_, nullptr, path.c_str());
    if (!node) {
        error = "not a bundle path: " + dir;
        return false;
    }
    lilv_world_load_bundle(world_, node);
    lilv_node_free(node);
    return true;
}

const LilvPlugin* Lv2World::find(const std::string& uri) const {
    LilvNode* node = lilv_new_uri(world_, uri.c_str());
    if (!node) return nullptr;
    const LilvPlugin* p = lilv_plugins_get_by_uri(lilv_world_get_all_plugins(world_), node);
    lilv_node_free(node);
    return p;
}

std::vector<const LilvPlugin*> Lv2World::all() const {
    std::vector<const LilvPlugin*> out;
    const LilvPlugins* plugins = lilv_world_get_all_plugins(world_);
    LILV_FOREACH (plugins, i, plugins) out.push_back(lilv_plugins_get(plugins, i));
    return out;
}

bool Lv2World::feature_supported(const std::string& uri) {
    static const char* const kSupported[] = {
        LV2_URID__map,
        LV2_URID__unmap,
        LV2_OPTIONS__options,
        LV2_BUF_SIZE__boundedBlockLength,
        // work() on a thread of the host's, never the processing one.
        LV2_WORKER__schedule,
        // Properties some plugins list as features; they ask nothing of us.
        LV2_CORE__hardRTCapable,
        LV2_CORE__isLive,
        // Inputs and outputs are always separate buffers here.
        LV2_CORE__inPlaceBroken,
        // Offered to every instance a chain loads (state_paths.h). makePath
        // only with a scratch folder, which a probe has none of, so a plugin
        // that requires it stays unsupported.
        LV2_STATE__mapPath,
        LV2_STATE__freePath,
    };
    for (const char* s : kSupported)
        if (uri == s) return true;
    return false;
}

// What the probe record says of a control input: toggle, choices with
// their labels, integer steps, log scale, automatable, and its unit.
void Lv2World::describe_control(const LilvPlugin* p, const LilvPort* port, PortInfo& pi) const {
    pi.toggle = lilv_port_has_property(p, port, n.toggled);
    pi.logarithmic = lilv_port_has_property(p, port, n.logarithmic);
    pi.automatable = !lilv_port_has_property(p, port, n.not_automatic);
    const bool integer = lilv_port_has_property(p, port, n.integer);
    if (pi.toggle) {
        pi.steps = 2;
    } else if (lilv_port_has_property(p, port, n.enumeration)) {
        pi.discrete = true;
        // Labels only when the scale points are the evenly spaced values
        // from min to max that contracts/api's `steps` describes; otherwise
        // the choices cannot be named by index, and it reads as a range.
        std::vector<std::pair<float, std::string>> points;
        if (LilvScalePoints* sp = lilv_port_get_scale_points(p, port)) {
            LILV_FOREACH (scale_points, i, sp) {
                const LilvScalePoint* pt = lilv_scale_points_get(sp, i);
                points.emplace_back(lilv_node_as_float(lilv_scale_point_get_value(pt)),
                                    node_string(lilv_scale_point_get_label(pt)));
            }
            lilv_scale_points_free(sp);
        }
        std::sort(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        bool even = points.size() >= 2 && points.size() <= 4096 && points.front().first == pi.min &&
                    points.back().first == pi.max;
        const float step = even ? (pi.max - pi.min) / float(points.size() - 1) : 0.f;
        for (std::size_t k = 0; even && k < points.size(); ++k)
            even = std::fabs(points[k].first - (pi.min + step * float(k))) <= 1e-4f * std::max(1.f, std::fabs(step));
        if (even) {
            pi.enumeration = true;
            pi.steps = uint32_t(points.size());
            for (auto& pt : points) pi.labels.push_back(std::move(pt.second));
        }
    }
    if (integer) pi.discrete = true;
    if (!pi.toggle && !pi.enumeration && integer && pi.max > pi.min && pi.max - pi.min < 4096.f &&
        std::floor(pi.min) == pi.min && std::floor(pi.max) == pi.max)
        pi.steps = uint32_t(pi.max - pi.min) + 1;
    if (LilvNode* unit = lilv_port_get(p, port, n.unit)) {
        // units.ttl gives each unit a symbol ("dB", "Hz"); a plugin's own
        // unit is a blank node with one. A unit URI whose description is
        // not installed falls back to its name.
        if (LilvNode* sym = lilv_world_get(world_, unit, n.unit_symbol, nullptr)) {
            pi.units = node_string(sym);
            lilv_node_free(sym);
        } else if (lilv_node_is_uri(unit)) {
            const std::string u = node_string(unit);
            const auto cut = u.find_last_of("#/");
            pi.units = cut == std::string::npos ? u : u.substr(cut + 1);
        }
        lilv_node_free(unit);
    }
}

PluginInfo Lv2World::describe(const LilvPlugin* p) const {
    PluginInfo info;
    info.format = "lv2";
    info.uri = node_string(lilv_plugin_get_uri(p));
    if (LilvNode* name = lilv_plugin_get_name(p)) {
        info.name = node_string(name);
        lilv_node_free(name);
    }
    info.class_label = node_string(lilv_plugin_class_get_label(lilv_plugin_get_class(p)));
    if (LilvNode* author = lilv_plugin_get_author_name(p)) {
        info.vendor = node_string(author);
        lilv_node_free(author);
    }
    // LV2 versions a plugin by lv2:minorVersion and lv2:microVersion; it has
    // no major one (an incompatible plugin gets a new URI).
    {
        LilvNode* minor = lilv_world_get(world_, lilv_plugin_get_uri(p), n.minor_version, nullptr);
        LilvNode* micro = lilv_world_get(world_, lilv_plugin_get_uri(p), n.micro_version, nullptr);
        if (minor && lilv_node_is_int(minor))
            info.version = std::to_string(lilv_node_as_int(minor)) + "." +
                           std::to_string(micro && lilv_node_is_int(micro) ? lilv_node_as_int(micro) : 0);
        lilv_node_free(minor);
        lilv_node_free(micro);
    }
    // Its class and the class's ancestors, broadest first, without the root
    // (lv2:Plugin says nothing a browser can group by).
    {
        const LilvPluginClasses* classes = lilv_world_get_plugin_classes(world_);
        const LilvPluginClass* c = lilv_plugin_get_class(p);
        std::vector<std::string> chain;
        for (int guard = 0; c && guard < 16; ++guard) {
            if (node_string(lilv_plugin_class_get_uri(c)) == LV2_CORE__Plugin) break;
            // lv2core labels its classes "Dynamics Plugin", "Amplifier
            // Plugin"; a browser groups by "Dynamics".
            std::string label = node_string(lilv_plugin_class_get_label(c));
            const std::string suffix = " Plugin";
            if (label.size() > suffix.size() && label.compare(label.size() - suffix.size(), suffix.size(), suffix) == 0)
                label.resize(label.size() - suffix.size());
            if (!label.empty()) chain.push_back(std::move(label));
            const LilvNode* parent = lilv_plugin_class_get_parent_uri(c);
            if (!parent) break;
            c = lilv_plugin_classes_get_by_uri(classes, parent);
        }
        info.categories.assign(chain.rbegin(), chain.rend());
    }
    if (const LilvNode* b = lilv_plugin_get_bundle_uri(p)) {
        if (char* path = lilv_file_uri_parse(lilv_node_as_uri(b), nullptr)) {
            info.bundle = path;
            lilv_free(path);
            while (info.bundle.size() > 1 && info.bundle.back() == '/') info.bundle.pop_back();
        }
    }

    const uint32_t count = lilv_plugin_get_num_ports(p);
    std::vector<float> mins(count), maxs(count), defs(count);
    lilv_plugin_get_port_ranges_float(p, mins.data(), maxs.data(), defs.data());

    if (const LilvPort* lp = lilv_plugin_get_port_by_designation(p, n.output, n.latency_designation))
        info.latency_port = static_cast<int>(lilv_port_get_index(p, lp));
    else if (lilv_plugin_has_latency(p))
        info.latency_port = static_cast<int>(lilv_plugin_get_latency_port_index(p));
    if (const LilvPort* lp = lilv_plugin_get_port_by_designation(p, n.input, n.enabled_designation))
        info.enabled_port = static_cast<int>(lilv_port_get_index(p, lp));

    for (uint32_t i = 0; i < count; ++i) {
        const LilvPort* port = lilv_plugin_get_port_by_index(p, i);
        PortInfo pi;
        pi.index = i;
        pi.symbol = node_string(lilv_port_get_symbol(p, port));
        if (LilvNode* nm = lilv_port_get_name(p, port)) {
            pi.name = node_string(nm);
            lilv_node_free(nm);
        }
        pi.input = lilv_port_is_a(p, port, n.input);
        pi.optional = lilv_port_has_property(p, port, n.optional);
        if (lilv_port_is_a(p, port, n.audio))
            pi.kind = PortKind::Audio;
        else if (lilv_port_is_a(p, port, n.control))
            pi.kind = PortKind::Control;
        else if (lilv_port_is_a(p, port, n.atom))
            pi.kind = PortKind::Atom;
        else if (lilv_port_is_a(p, port, n.cv))
            pi.kind = PortKind::CV;
        pi.min = std::isnan(mins[i]) ? 0.f : mins[i];
        pi.max = std::isnan(maxs[i]) ? 0.f : maxs[i];
        pi.def = std::isnan(defs[i]) ? pi.min : defs[i];
        pi.reports_latency = static_cast<int>(i) == info.latency_port;
        if (pi.kind == PortKind::Control && pi.input) describe_control(p, port, pi);
        pi.sidechain = pi.kind == PortKind::Audio && pi.input && lilv_port_has_property(p, port, n.sidechain);
        if (pi.sidechain) ++info.sidechain_in;
        else if (pi.kind == PortKind::Audio) (pi.input ? info.audio_in : info.audio_out)++;
        info.ports.push_back(std::move(pi));
    }

    if (LilvNodes* req = lilv_plugin_get_required_features(p)) {
        LILV_FOREACH (nodes, i, req) {
            const std::string f = node_string(lilv_nodes_get(req, i));
            info.required_features.push_back(f);
            if (!feature_supported(f)) info.missing_features.push_back(f);
        }
        lilv_nodes_free(req);
    }
    return info;
}


// ---------------------------------------------------------------------------
// Processor

namespace {

class Lv2Processor final : public Processor {
public:
    Lv2Processor(Lv2World& world, const ChainConfig& config)
        : max_block_(static_cast<int32_t>(config.max_frames)),
          nominal_block_(static_cast<int32_t>(config.block_frames)),
          rate_f_(static_cast<float>(config.sample_rate)), offline_(config.offline) {
        UridMap& u = world.urids();
        const LV2_URID atom_int = u.map(LV2_ATOM__Int);
        const LV2_URID atom_float = u.map(LV2_ATOM__Float);
        options_ = {
            {LV2_OPTIONS_INSTANCE, 0, u.map(LV2_BUF_SIZE__minBlockLength), sizeof(int32_t),
             atom_int, &min_block_},
            {LV2_OPTIONS_INSTANCE, 0, u.map(LV2_BUF_SIZE__maxBlockLength), sizeof(int32_t),
             atom_int, &max_block_},
            {LV2_OPTIONS_INSTANCE, 0, u.map(LV2_BUF_SIZE__nominalBlockLength), sizeof(int32_t),
             atom_int, &nominal_block_},
            {LV2_OPTIONS_INSTANCE, 0, u.map(LV2_PARAMETERS__sampleRate), sizeof(float),
             atom_float, &rate_f_},
            {LV2_OPTIONS_INSTANCE, 0, 0, 0, 0, nullptr},
        };
        map_f_ = {LV2_URID__map, u.map_feature()};
        unmap_f_ = {LV2_URID__unmap, u.unmap_feature()};
        options_f_ = {LV2_OPTIONS__options, options_.data()};
        bounded_f_ = {LV2_BUF_SIZE__boundedBlockLength, nullptr};
        atom_sequence_ = u.map(LV2_ATOM__Sequence);
        atom_chunk_ = u.map(LV2_ATOM__Chunk);
        // Ours come first in every list, ahead of the ones lilv adds to
        // save() and restore() (ADR-0029 §6, "Lilv").
        state_paths_ = config.state_paths;
        if (StatePaths* sp = config.state_paths) {
            for (const LV2_Feature* each : {sp->make_path_feature(), sp->map_path_feature(), sp->free_path_feature()})
                if (each) path_features_.push_back(each);
        }
        std::size_t k = 0;
        for (const LV2_Feature* each : {&map_f_, &unmap_f_, &options_f_, &bounded_f_}) save_features_[k++] = each;
        for (const LV2_Feature* each : path_features_) save_features_[k++] = each;
        save_features_[k] = nullptr;
    }

    ~Lv2Processor() override {
        // work() must not outlive its instance, nor run beside deactivate().
        // One that never returns may still touch this processor, the
        // world's URID map or its library, and any destructor from here on
        // frees one of them under it: a hung plugin would become a crash.
        // The host ends now instead, Faulted; whatever Fault there was is
        // already sent (the host's sends block until written).
        if (worker_ && !worker_->stop()) {
            std::fflush(nullptr);
            _exit(plugin::kHostExitFaulted);
        }
        for (LilvInstance* inst : instances_) {
            if (active_) lilv_instance_deactivate(inst);
            lilv_instance_free(inst);
        }
    }

    bool init(Lv2World& world, const LilvPlugin* p, PluginInfo info, uint32_t sample_rate, uint32_t channels,
              const std::vector<float*>& in, const std::vector<float*>& out,
              const std::vector<float*>& key, ChainError& error) {
        world_ = &world;
        plugin_ = p;
        info_ = std::move(info);
        const std::string who = info_.name + " <" + info_.uri + ">";
        if (!info_.missing_features.empty()) {
            error.reason = Refusal::UnsupportedFeature;
            error.message = who + " requires " + info_.missing_features.front();
            return false;
        }
        for (const PortInfo& port : info_.ports) {
            if ((port.kind == PortKind::CV || port.kind == PortKind::Other) && !port.optional) {
                error.reason = Refusal::UnsupportedPort;
                error.message = who + ": port '" + port.symbol + "' has a type this host cannot connect";
                return false;
            }
        }
        uint32_t replicas = 0;
        if (info_.audio_in == channels && info_.audio_out == channels)
            replicas = 1;
        else if (info_.audio_in == 1 && info_.audio_out == 1)
            replicas = channels;
        if (replicas == 0) {
            error.reason = Refusal::ChannelMismatch;
            error.message = who + " declares " + std::to_string(info_.audio_in) + " in / " +
                            std::to_string(info_.audio_out) + " out; the chain carries " +
                            std::to_string(channels) + " channels";
            return false;
        }

        controls_.resize(info_.ports.size(), 0.f);
        for (const PortInfo& port : info_.ports) {
            if (port.kind != PortKind::Control) continue;
            controls_[port.index] = port.def;
            if (port.input) {
                if (static_cast<int>(port.index) == info_.enabled_port)
                    bypass_dense_ = static_cast<int>(dense_.size());
                dense_.push_back(port.index);
            }
        }

        // A plugin asking for the worker, required or optional, gets one
        // queue pair per replica: each instance's schedule handle is its own.
        if (lilv_plugin_has_feature(p, world.n.worker_schedule)) {
            worker_ = std::make_unique<Lv2Worker>(replicas);
            worker_->set_synchronous(offline_);
        }
        features_.resize(replicas);
        for (uint32_t r = 0; r < replicas; ++r) {
            Features& f = features_[r];
            std::size_t k = 0;
            for (const LV2_Feature* each : {&map_f_, &unmap_f_, &options_f_, &bounded_f_}) f.list[k++] = each;
            if (worker_) f.list[k++] = worker_->feature(r);
            for (const LV2_Feature* each : path_features_) f.list[k++] = each;
            f.list[k] = nullptr;
        }

        for (uint32_t r = 0; r < replicas; ++r) {
            LilvInstance* inst = lilv_plugin_instantiate(p, sample_rate, features_[r].list);
            if (!inst) {
                error.reason = Refusal::InstantiateFailed;
                error.message = who + " failed to instantiate";
                return false;
            }
            instances_.push_back(inst);
            if (worker_)
                worker_->start(r, lilv_instance_get_handle(inst),
                               static_cast<const LV2_Worker_Interface*>(
                                   lilv_instance_get_extension_data(inst, LV2_WORKER__interface)));
            uint32_t audio_in = 0, audio_out = 0, key_in = 0;
            for (const PortInfo& port : info_.ports) {
                void* where = nullptr;
                switch (port.kind) {
                case PortKind::Audio: {
                    // Replicated: replica r is channel r. Otherwise port order
                    // is channel order.
                    if (port.sidechain) {
                        // With no key in the chain, the plugin's own input:
                        // an LV2 port must be connected, and silence would
                        // be a silent key, which no key is not (ADR-0011
                        // Amendment 2 item 3). In and out are different
                        // stages, so this input is never being written.
                        const uint32_t k = replicas > 1 ? r : key_in++;
                        const std::vector<float*>& from = key.empty() ? in : key;
                        where = from[std::min<std::size_t>(k, from.size() - 1)];
                        break;
                    }
                    const uint32_t ch = replicas > 1 ? r : (port.input ? audio_in++ : audio_out++);
                    where = port.input ? in[ch] : out[ch];
                    break;
                }
                case PortKind::Control:
                    where = &controls_[port.index];
                    break;
                case PortKind::Atom:
                    atoms_.push_back({port.input, std::vector<uint64_t>(kAtomBytes / 8, 0)});
                    where = atoms_.back().words.data();
                    break;
                default:
                    break;  // optional CV or unknown: left unconnected (null)
                }
                lilv_instance_connect_port(inst, port.index, where);
            }
        }
        reset_atom_ports();
        for (LilvInstance* inst : instances_) lilv_instance_activate(inst);
        active_ = true;
        // After activation, so work() never runs beside it; before a restore
        // that may schedule, and before the first run().
        if (worker_ && !worker_->start_thread()) {
            error.reason = Refusal::InstantiateFailed;
            error.message = who + ": its worker thread could not be started";
            return false;
        }
        return true;
    }

    uint32_t replicas() const noexcept override { return static_cast<uint32_t>(instances_.size()); }

    void run(uint32_t frames) noexcept SONORA_RT override {
        reset_atom_ports();
        for (std::size_t r = 0; r < instances_.size(); ++r) {
            lilv_instance_run(instances_[r], frames);
            if (worker_) worker_->deliver(static_cast<uint32_t>(r));
        }
        if (info_.latency_port >= 0) {
            const float v = controls_[static_cast<std::size_t>(info_.latency_port)];
            latency_.store((std::isfinite(v) && v > 0.f) ? static_cast<uint32_t>(std::lround(v)) : 0,
                           std::memory_order_relaxed);
        }
    }

    uint32_t latency() const noexcept SONORA_RT override { return latency_.load(std::memory_order_relaxed); }
    uint64_t work_refused() const noexcept override { return worker_ ? worker_->refused() : 0; }

    // The latency port is an output written in run(), so the new latency is
    // read from the next block, which the caller runs (host --reactivate
    // validates the chain again).
    // LV2's activate() cannot fail; a work() that has not returned by the
    // deadline can, and then nothing is deactivated.
    bool reactivate(uint64_t deadline_ns, std::string& error) override {
        std::unique_lock<std::timed_mutex> no_work;
        if (worker_) {
            no_work = worker_->exclude_work(deadline_ns);
            if (!no_work.owns_lock()) {
                error = "was not re-activated: its worker never returned from work()";
                return false;
            }
        }
        for (LilvInstance* inst : instances_) lilv_instance_deactivate(inst);
        for (LilvInstance* inst : instances_) lilv_instance_activate(inst);
        return true;
    }

    uint32_t param_count() const noexcept override { return static_cast<uint32_t>(dense_.size()); }

    // LV2 control ports are read once per run(), so a change lands at the
    // block start whatever its offset (ADR-0012 §5.1). The engine clamps to
    // the described range; so does this, against a misbehaving engine.
    bool set_param(uint32_t dense, float value, uint32_t) noexcept SONORA_RT override {
        if (dense >= dense_.size() || !std::isfinite(value)) return false;
        const PortInfo& p = info_.ports[dense_[dense]];
        if (p.min < p.max) value = std::min(std::max(value, p.min), p.max);
        controls_[p.index] = value;
        return true;
    }

    bool param_index(const std::string& symbol, uint32_t& dense) const override {
        for (std::size_t d = 0; d < dense_.size(); ++d)
            if (info_.ports[dense_[d]].symbol == symbol) {
                dense = static_cast<uint32_t>(d);
                return true;
            }
        return false;
    }

    const PortInfo& param_port(uint32_t dense) const override { return info_.ports[dense_[dense]]; }
    std::string param_key(uint32_t dense) const override { return info_.ports[dense_[dense]].symbol; }
    std::string param_symbol(uint32_t dense) const override { return info_.ports[dense_[dense]].symbol; }
    float param_default(uint32_t dense) const override { return info_.ports[dense_[dense]].def; }
    int bypass_param() const noexcept SONORA_RT override { return bypass_dense_; }
    // lv2:enabled is 1 while processing.
    float bypass_value(bool bypassed) const noexcept SONORA_RT override { return bypassed ? 0.f : 1.f; }

    void param_range(uint32_t dense, float& min, float& max) const override {
        const PortInfo& p = info_.ports[dense_[dense]];
        min = std::min(p.min, p.max);
        max = std::max(p.min, p.max);
    }

    // One section: the plugin's state:interface save(), as Turtle. Port
    // values are left out (no get_value): they are the engine's, through the
    // table, and win over a state anyway (host_control.h, ordering). The LV2
    // state spec lets save() run beside run(). Replicas are copies of
    // replica 0. A plugin without state:interface keeps no state of its own.
    SaveResult save_state(std::vector<std::string>& sections, std::string& error) override {
        if (!has_state_interface()) return SaveResult::Empty;
        UridMap& u = world_->urids();
        LilvState* state = lilv_state_new_from_instance(plugin_, instances_[0], u.map_feature(), nullptr,
                                                         nullptr, nullptr, nullptr, nullptr, nullptr,
                                                         LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE, save_features_);
        if (!state) {
            error = info_.name + " <" + info_.uri + ">: its state could not be saved";
            return SaveResult::Failed;
        }
        char* text = lilv_state_to_string(world_->world(), u.map_feature(), u.unmap_feature(), state,
                                          kStateUri, nullptr);
        lilv_state_free(state);
        if (!text) {
            error = info_.name + " <" + info_.uri + ">: its state could not be written as Turtle";
            return SaveResult::Failed;
        }
        sections = {std::string(text)};
        lilv_free(text);
        return SaveResult::Saved;
    }

    // Before the processing thread starts: restore() is in LV2's
    // instantiation threading class and must never run beside run().
    bool restore_state(const std::vector<std::string>& sections, uint64_t deadline_ns,
                       std::string& error) override {
        if (sections.empty()) return true;
        const std::string who = info_.name + " <" + info_.uri + ">";
        if (sections.size() != 1) {
            error = who + ": an LV2 state has one section, not " + std::to_string(sections.size());
            return false;
        }
        if (!has_state_interface()) {
            error = who + " keeps no state of its own";
            return false;
        }
        UridMap& u = world_->urids();
        LilvState* state = lilv_state_new_from_string(world_->world(), u.map_feature(), sections[0].c_str());
        if (!state) {
            error = who + ": the state is not one lilv can read";
            return false;
        }
        const LilvNode* of = lilv_state_get_plugin_uri(state);
        if (!of || info_.uri != lilv_node_as_uri(of)) {
            error = who + ": the state is another plugin's";
            lilv_state_free(state);
            return false;
        }
        {
            // restore() is in the instantiation class: never beside work().
            // What it schedules is answered in the first run().
            std::unique_lock<std::timed_mutex> no_work;
            if (worker_) {
                no_work = worker_->exclude_work(deadline_ns);
                if (!no_work.owns_lock()) {
                    error = who + ": its worker never returned from work(), so the state was not restored";
                    lilv_state_free(state);
                    return false;
                }
            }
            for (std::size_t r = 0; r < instances_.size(); ++r)
                lilv_state_restore(state, instances_[r], nullptr, nullptr, 0, features_[r].list);
        }
        lilv_state_free(state);
        return true;
    }

    // The slot is the atom:Path property whose URI ends "#<slot>" in the
    // plugin's own save (a native bundle's is "<plugin uri>#<slot>", which
    // is also what is tried when the slot holds nothing yet). Only that
    // property is handed to restore(): a plugin keeps what a restore does
    // not name (DPF does). The caller has parked run(); this keeps work()
    // out as restore_state does.
    bool set_file(const std::string& slot, const std::string& path, uint64_t deadline_ns,
                  std::string& error) override {
        const std::string who = info_.name + " <" + info_.uri + ">";
        const auto* iface = instances_.empty() ? nullptr
                                               : static_cast<const LV2_State_Interface*>(lilv_instance_get_extension_data(
                                                     instances_[0], LV2_STATE__interface));
        if (!iface || !iface->save || !iface->restore) {
            error = who + " has no file slots";
            return false;
        }
        if (!path.empty()) {
            std::FILE* f = std::fopen(path.c_str(), "rb");
            if (!f) {
                error = "cannot read " + path + ": " + std::strerror(errno);
                return false;
            }
            std::fclose(f);
        }
        UridMap& u = world_->urids();
        FileKey key{&u, "#" + slot, u.map(LV2_ATOM__Path), 0};
        iface->save(lilv_instance_get_handle(instances_[0]), &FileKey::store, &key,
                    LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE, save_features_);
        if (key.found == 0) key.found = u.map((info_.uri + key.tail).c_str());
        // The operator chose this file: the next save brings it into the
        // session's Plugin Files, as a passed-through path never is.
        if (state_paths_) state_paths_->choose(path);
        FileValue value{key.found, key.path_type, path};
        std::unique_lock<std::timed_mutex> no_work;
        if (worker_) {
            no_work = worker_->exclude_work(deadline_ns);
            if (!no_work.owns_lock()) {
                error = who + ": its worker never returned from work(), so the file was not loaded";
                return false;
            }
        }
        // A native plugin's restore answers success whatever its load did;
        // its own reason comes through the window (loader.h).
        FileRefusalWindow refusal;
        for (std::size_t r = 0; r < instances_.size(); ++r) {
            const LV2_State_Status st = iface->restore(lilv_instance_get_handle(instances_[r]), &FileValue::retrieve,
                                                       &value, 0, features_[r].list);
            if (st != LV2_STATE_SUCCESS) {
                error = who + " refused the file (LV2 state status " + std::to_string(int(st)) + ")";
                return false;
            }
            const std::string why = refusal.take();
            if (!why.empty()) {
                error = why;
                return false;
            }
        }
        return true;
    }

private:
    static constexpr const char* kStateUri = "urn:sonora:plugin-state";

    struct FileKey {
        UridMap* map;
        std::string tail;
        LV2_URID path_type;
        LV2_URID found;
        static LV2_State_Status store(LV2_State_Handle h, uint32_t key, const void*, size_t, uint32_t type,
                                      uint32_t) {
            auto* k = static_cast<FileKey*>(h);
            const char* uri = k->map->unmap(key);
            const std::size_t n = uri ? std::strlen(uri) : 0;
            if (type == k->path_type && n >= k->tail.size() &&
                std::strcmp(uri + n - k->tail.size(), k->tail.c_str()) == 0)
                k->found = key;
            return LV2_STATE_SUCCESS;
        }
    };
    struct FileValue {
        LV2_URID key, type;
        std::string path;
        static const void* retrieve(LV2_State_Handle h, uint32_t key, size_t* size, uint32_t* type,
                                    uint32_t* flags) {
            auto* v = static_cast<FileValue*>(h);
            if (key != v->key) return nullptr;
            *size = v->path.size() + 1;
            *type = v->type;
            *flags = LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE;
            return v->path.c_str();
        }
    };

    bool has_state_interface() const {
        return !instances_.empty() &&
               lilv_instance_get_extension_data(instances_[0], LV2_STATE__interface) != nullptr;
    }

    void reset_atom_ports() noexcept {
        for (auto& a : atoms_) {
            auto* atom = reinterpret_cast<LV2_Atom*>(a.words.data());
            if (a.input) {
                atom->size = sizeof(LV2_Atom_Sequence_Body);
                atom->type = atom_sequence_;
                reinterpret_cast<LV2_Atom_Sequence*>(atom)->body.unit = 0;
                reinterpret_cast<LV2_Atom_Sequence*>(atom)->body.pad = 0;
            } else {
                // An output atom port is told its capacity this way (LV2 atom spec).
                atom->size = static_cast<uint32_t>(kAtomBytes - sizeof(LV2_Atom));
                atom->type = atom_chunk_;
            }
        }
    }

    Lv2World* world_ = nullptr;
    const LilvPlugin* plugin_ = nullptr;
    std::vector<LilvInstance*> instances_;  // one, or one per channel
    std::vector<float> controls_;           // indexed by port; shared by replicas
    std::vector<uint32_t> dense_;           // dense index -> input control port
    int bypass_dense_ = -1;
    struct AtomBuffer {
        bool input;
        std::vector<uint64_t> words;  // 8-byte aligned, as atoms require
    };
    std::vector<AtomBuffer> atoms_;  // replica-major, one per atom port
    // Written by run() on the processing thread, read by the main thread
    // for Loaded and Reconfigured: one word, no ordering with anything else.
    std::atomic<uint32_t> latency_{0};
    // An instance that failed half way through init was never activated,
    // and LV2 forbids deactivating it.
    bool active_ = false;

    // Features handed to every instance. Built once, address-stable: the
    // processor lives on the heap and is never moved.
    int32_t min_block_ = 0, max_block_, nominal_block_;
    float rate_f_;
    std::vector<LV2_Options_Option> options_;
    LV2_Feature map_f_, unmap_f_, options_f_, bounded_f_;
    // Per replica, since the worker's schedule handle is per instance.
    // Sized once in init, before any instance holds a pointer into it.
    struct Features {
        const LV2_Feature* list[9];
    };
    std::vector<Features> features_;
    // makePath, mapPath, freePath (state_paths.h), when the chain gave them.
    std::vector<const LV2_Feature*> path_features_;
    StatePaths* state_paths_ = nullptr;
    // save() runs beside run(), and only run() and restore() may schedule:
    // a second producer would break the request ring, so no worker here.
    const LV2_Feature* save_features_[8] = {};
    std::unique_ptr<Lv2Worker> worker_;
    // Render mode (ADR-0305): LV2 has no offline flag, so only the worker
    // knows; the plugin cannot tell.
    bool offline_ = false;
    LV2_URID atom_sequence_, atom_chunk_;
};

}  // namespace

std::unique_ptr<Processor> Lv2World::instantiate(const std::string& uri, const ChainConfig& config,
                                                 const std::vector<float*>& in,
                                                 const std::vector<float*>& out,
                                                 const std::vector<float*>& key,
                                                 ChainError& error) {
    const LilvPlugin* p = find(uri);
    if (!p) {
        error.reason = Refusal::NotFound;
        error.message = "no LV2 plugin with URI " + uri + " is installed";
        return nullptr;
    }
    // A Sonora native plugin pulls the insert's telemetry block while it is
    // instantiated (loader.h); any other plugin never asks.
    TelemetryOffer telemetry(config.telemetry);
    auto proc = std::make_unique<Lv2Processor>(*this, config);
    if (!proc->init(*this, p, describe(p), config.sample_rate, config.channels, in, out, key, error)) return nullptr;
    return proc;
}

}  // namespace sonora::plugin_host
