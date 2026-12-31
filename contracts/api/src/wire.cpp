// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/wire.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>

#include "sonora/api/audio_device.h"
#include "sonora/api/audio_output.h"
#include "sonora/api/autosave_restore.h"
#include "sonora/api/bounce.h"
#include "sonora/api/device_set.h"
#include "sonora/api/loop_preview.h"
#include "sonora/api/ltc_sync.h"
#include "sonora/api/missing_media.h"
#include "sonora/api/agent_control.h"
#include "sonora/api/agent_ui_relay.h"
#include "sonora/api/plugin_editor.h"
#include "sonora/api/render.h"
#include "sonora/api/state_block.h"

namespace sonora::api::wire {

namespace {

class Writer {
public:
    explicit Writer(std::string& out, Type type) : out_(out) {
        out_.clear();
        out_.push_back(static_cast<char>(type));
    }
    void u32(uint32_t v) {
        for (int i = 0; i < 4; ++i) out_.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
    }
    void u64(uint64_t v) {
        for (int i = 0; i < 8; ++i) out_.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
    }
    void i32(int32_t v) { u32(static_cast<uint32_t>(v)); }
    void f32(float v) {
        uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        u32(bits);
    }
    void str(const std::string& s) {
        u32(static_cast<uint32_t>(s.size()));
        out_.append(s);
    }
    void list(const std::vector<std::string>& v) {
        u32(static_cast<uint32_t>(v.size()));
        for (const auto& s : v) str(s);
    }

private:
    std::string& out_;
};

class Reader {
public:
    Reader(std::string_view in, std::string& error) : in_(in), error_(error) {}

    bool type(Type expected) {
        if (in_.empty()) return fail("empty message");
        if (static_cast<uint8_t>(in_[0]) != static_cast<uint8_t>(expected)) {
            return fail("message type " + std::to_string(static_cast<uint8_t>(in_[0])) +
                        " where type " + std::to_string(static_cast<uint8_t>(expected)) +
                        " was expected");
        }
        pos_ = 1;
        return true;
    }
    bool u32(uint32_t& v) {
        if (!need(4)) return false;
        v = 0;
        for (int i = 0; i < 4; ++i) {
            v |= static_cast<uint32_t>(static_cast<uint8_t>(in_[pos_ + i])) << (8 * i);
        }
        pos_ += 4;
        return true;
    }
    bool u64(uint64_t& v) {
        if (!need(8)) return false;
        v = 0;
        for (int i = 0; i < 8; ++i) {
            v |= static_cast<uint64_t>(static_cast<uint8_t>(in_[pos_ + i])) << (8 * i);
        }
        pos_ += 8;
        return true;
    }
    bool i32(int32_t& v) {
        uint32_t u = 0;
        if (!u32(u)) return false;
        v = static_cast<int32_t>(u);
        return true;
    }
    bool f32(float& v) {
        uint32_t bits = 0;
        if (!u32(bits)) return false;
        std::memcpy(&v, &bits, sizeof v);
        return true;
    }
    bool str(std::string& s, std::size_t cap = kMaxText) {
        uint32_t n = 0;
        if (!u32(n)) return false;
        if (n > cap) {
            return fail("a string of " + std::to_string(n) + " bytes, over the cap of " +
                        std::to_string(cap));
        }
        if (!need(n)) return false;
        s.assign(in_.data() + pos_, n);
        pos_ += n;
        return true;
    }
    bool list(std::vector<std::string>& v, std::size_t cap = kMaxListEntries) {
        uint32_t n = 0;
        if (!u32(n)) return false;
        if (n > cap) {
            return fail("a list of " + std::to_string(n) + " entries, over the cap of " +
                        std::to_string(cap));
        }
        v.clear();
        for (uint32_t i = 0; i < n; ++i) {
            std::string s;
            if (!str(s)) return false;
            v.push_back(std::move(s));
        }
        return true;
    }
    // A bool is a u32 that is 0 or 1; anything else is a peer that does not
    // mean what it says.
    bool flag(bool& out) {
        uint32_t v = 0;
        if (!u32(v)) return false;
        if (v > 1) return fail("a flag of " + std::to_string(v) + ", where 0 or 1 was expected");
        out = v == 1;
        return true;
    }
    // A count of entries to follow, refused past `cap` before anything is
    // reserved for them.
    bool count(uint32_t& n, std::size_t cap, const char* what) {
        if (!u32(n)) return false;
        if (n > cap) {
            return fail(std::string("a list of ") + std::to_string(n) + " " + what +
                        ", over the cap of " + std::to_string(cap));
        }
        return true;
    }
    template <typename E>
    bool enumeration(E& out, uint32_t last) {
        uint32_t v = 0;
        if (!u32(v)) return false;
        if (v > last) return fail("enum value " + std::to_string(v) + " is unknown here");
        out = static_cast<E>(v);
        return true;
    }
    bool done() {
        if (pos_ != in_.size()) {
            return fail(std::to_string(in_.size() - pos_) + " bytes left over");
        }
        return true;
    }
    bool fail(const std::string& why) {
        error_ = why;
        return false;
    }

private:
    bool need(std::size_t n) {
        if (in_.size() - pos_ < n) return fail("message cut short");
        return true;
    }

    std::string_view in_;
    std::string& error_;
    std::size_t pos_ = 0;
};

constexpr uint32_t kLastDispatchResult = static_cast<uint32_t>(DispatchResult::Failed);
constexpr uint32_t kLastParam = static_cast<uint32_t>(ParamId::VolumeTrim);
constexpr uint32_t kLastGesture = static_cast<uint32_t>(Gesture::Release);
constexpr uint32_t kLastAction = static_cast<uint32_t>(ModelAction::DiscardAutosave);
constexpr uint32_t kLastEvent = static_cast<uint32_t>(EventKind::AudioOutput);
constexpr uint32_t kEventFlags = kFolderUntitled | kFolderReadOnly;
constexpr uint32_t kLastUpdate = static_cast<uint32_t>(ModelUpdateKind::SnapshotPart);
constexpr uint32_t kLastFormat = static_cast<uint32_t>(PluginFormat::Vst3);
constexpr uint32_t kLastBridge = static_cast<uint32_t>(PluginBridge::Yabridge);

}  // namespace

bool peek_type(std::string_view bytes, Type& out) {
    if (bytes.empty()) return false;
    out = static_cast<Type>(static_cast<uint8_t>(bytes[0]));
    return true;
}

void encode(const Hello& m, std::string& out) {
    Writer w(out, Type::Hello);
    w.u32(m.protocol_version);
    w.u32(m.state_layout_version);
    w.u32(m.sample_rate);
    w.u32(m.buffer_frames);
    w.u32(m.track_count);
    w.list(m.track_names);
    w.list(m.implemented_commands);
    w.list(m.capabilities);
    w.u32(m.input_count);
    w.u32(m.output_count);
    w.list(m.output_names);
}

void encode(const CommandRequest& m, std::string& out) {
    Writer w(out, Type::CommandRequest);
    w.u64(m.seq);
    w.str(m.command);
    w.i32(m.target);
    w.str(m.argument);
}

void encode(const ParameterChange& m, std::string& out) {
    Writer w(out, Type::ParameterChange);
    w.u64(m.seq);
    w.u32(m.track);
    w.u32(static_cast<uint32_t>(m.param));
    w.f32(m.value);
    w.u32(static_cast<uint32_t>(m.gesture));
    w.u64(m.id);
}

void encode(const ModelRequest& m, std::string& out) {
    Writer w(out, Type::ModelRequest);
    w.u64(m.seq);
    w.u32(static_cast<uint32_t>(m.action));
    w.str(m.op);
}

void encode(const CommandReply& m, std::string& out) {
    Writer w(out, Type::CommandReply);
    w.u64(m.seq);
    w.u32(static_cast<uint32_t>(m.result));
    w.str(m.message);
    w.u64(m.restored_from_autosave_at);
}

void encode(const EngineEvent& m, std::string& out) {
    Writer w(out, Type::EngineEvent);
    w.u32(static_cast<uint32_t>(m.kind));
    w.i32(m.track);
    w.u64(m.frame);
    w.u64(m.insert);
    w.str(m.text);
    w.u32(m.flags);
}

void encode(const ModelUpdate& m, std::string& out) {
    Writer w(out, Type::ModelUpdate);
    w.u32(static_cast<uint32_t>(m.kind));
    w.u64(m.revision);
    w.u64(m.undo_floor);
    w.u64(m.next_id);
    w.str(m.bytes);
    w.str(m.label);
    w.u64(m.part_count);
    w.u64(m.part_bytes);
}

void encode(const PluginParameterChange& m, std::string& out) {
    Writer w(out, Type::PluginParameterChange);
    w.u64(m.seq);
    w.u64(m.insert);
    w.str(m.key);
    w.f32(m.value);
}

bool encode(const PluginCatalog& m, std::string& out, std::string& error) {
    if (m.plugins.size() > kMaxCatalogPlugins) {
        error = "a catalog of " + std::to_string(m.plugins.size()) + " plugins, over the cap of " +
                std::to_string(kMaxCatalogPlugins);
        return false;
    }
    for (const PluginInfo& p : m.plugins) {
        if (p.params.size() > kMaxPluginParams) {
            error = p.name + " has " + std::to_string(p.params.size()) +
                    " parameters, over the cap of " + std::to_string(kMaxPluginParams);
            return false;
        }
        if (p.categories.size() > kMaxPluginCategories) {
            error = p.name + " has " + std::to_string(p.categories.size()) +
                    " categories, over the cap of " + std::to_string(kMaxPluginCategories);
            return false;
        }
        for (const PluginParam& q : p.params) {
            if (q.key.size() > kMaxParamKeyBytes) {
                error = p.name + " parameter " + q.name + " has a key of " +
                        std::to_string(q.key.size()) + " bytes, over the cap of " +
                        std::to_string(kMaxParamKeyBytes);
                return false;
            }
            if (q.labels.size() > kMaxParamLabels) {
                error = p.name + " parameter " + q.name + " has " +
                        std::to_string(q.labels.size()) + " labels, over the cap of " +
                        std::to_string(kMaxParamLabels);
                return false;
            }
            if (q.section.size() > kMaxParamSectionBytes) {
                error = p.name + " parameter " + q.name + " has a section of " +
                        std::to_string(q.section.size()) + " bytes, over the cap of " +
                        std::to_string(kMaxParamSectionBytes);
                return false;
            }
        }
        if (p.meters.size() > kMaxPluginMeters || p.curves.size() > kMaxPluginCurves) {
            error = p.name + " has " + std::to_string(p.meters.size()) + " meters and " +
                    std::to_string(p.curves.size()) + " curves, over the caps of " +
                    std::to_string(kMaxPluginMeters) + " and " + std::to_string(kMaxPluginCurves);
            return false;
        }
    }
    Writer w(out, Type::PluginCatalog);
    w.u64(m.generation);
    w.u32(static_cast<uint32_t>(m.plugins.size()));
    for (const PluginInfo& p : m.plugins) {
        w.u32(static_cast<uint32_t>(p.format));
        w.str(p.id);
        w.str(p.name);
        w.str(p.vendor);
        w.str(p.version);
        w.list(p.categories);
        w.u32(p.inputs);
        w.u32(p.outputs);
        w.u32(p.key_inputs);
        w.u32(p.usable ? 1 : 0);
        w.str(p.refusal);
        w.u32(p.has_editor ? 1 : 0);
        w.u32(static_cast<uint32_t>(p.bridge));
        w.u32(static_cast<uint32_t>(p.params.size()));
        for (const PluginParam& q : p.params) {
            w.u32(q.index);
            w.str(q.key);
            w.str(q.name);
            w.f32(q.min);
            w.f32(q.max);
            w.f32(q.default_value);
            w.u32(q.flags);
            w.str(q.unit);
            w.u32(q.steps);
            w.list(q.labels);
            w.str(q.section);
            w.u32(q.widget);
            w.str(q.curve_source);
        }
        w.u32(static_cast<uint32_t>(p.meters.size()));
        for (const PluginMeterInfo& t : p.meters) {
            w.u32(t.slot);
            w.str(t.id);
            w.str(t.name);
            w.str(t.unit);
            w.u32(t.kind);
            w.f32(t.min);
            w.f32(t.max);
            w.u32(t.channel);
        }
        w.u32(static_cast<uint32_t>(p.curves.size()));
        for (const PluginCurveInfo& t : p.curves) {
            w.u32(t.slot);
            w.str(t.id);
            w.str(t.name);
            w.str(t.x_unit);
            w.str(t.y_unit);
            w.u32(t.points);
            w.u32(t.x_log ? 1 : 0);
            w.f32(t.x_min);
            w.f32(t.x_max);
            w.f32(t.y_min);
            w.f32(t.y_max);
        }
        const PluginBandLayout& l = p.layout;
        w.u32(l.kind);
        w.str(l.count_param);
        w.u32(l.count_base);
        w.list(l.crossovers);
        w.list(l.prefixes);
        w.list(l.gr_meters);
        w.u32(static_cast<uint32_t>(l.names.size()));
        for (const PluginBandNames& n : l.names) {
            w.u32(n.count);
            w.list(n.names);
        }
        w.str(l.curve);
        const PluginTrimLayout& t = l.trim;
        for (const std::string* f : {&t.depth_param, &t.range_param, &t.low_param, &t.high_param,
                                     &t.ceiling_param, &t.applied_curve, &t.excess_curve,
                                     &t.sat_meter, &t.rms_meter})
            w.str(*f);
        w.u32(t.bars);
        w.str(t.target_slot);
        w.u32(p.widen ? 1 : 0);   // protocol 122 (ADR-0367)
    }
    return true;
}

bool decode_hello_versions(std::string_view bytes, uint32_t& protocol_version,
                           uint32_t& state_layout_version, std::string& error) {
    Reader r(bytes, error);
    return r.type(Type::Hello) && r.u32(protocol_version) && r.u32(state_layout_version);
}

bool decode(std::string_view bytes, Hello& out, std::string& error) {
    Reader r(bytes, error);
    Hello m;
    if (!r.type(Type::Hello) || !r.u32(m.protocol_version) || !r.u32(m.state_layout_version)) {
        return false;
    }
    // A peer of another version is refused by its version, not by the
    // first field whose shape changed since (output_names, protocol 96).
    if (std::string v = version_mismatch(m.protocol_version, m.state_layout_version); !v.empty()) {
        return r.fail(v);
    }
    if (!r.u32(m.sample_rate) ||
        !r.u32(m.buffer_frames) || !r.u32(m.track_count) || !r.list(m.track_names) ||
        !r.list(m.implemented_commands) || !r.list(m.capabilities) || !r.u32(m.input_count) ||
        !r.u32(m.output_count) || !r.list(m.output_names) || !r.done()) {
        return false;
    }
    if (m.track_names.size() != m.track_count) {
        return r.fail("hello names " + std::to_string(m.track_names.size()) +
                      " tracks but counts " + std::to_string(m.track_count));
    }
    if (m.output_names.size() != m.output_count) {
        return r.fail("hello names " + std::to_string(m.output_names.size()) +
                      " outputs but counts " + std::to_string(m.output_count));
    }
    out = std::move(m);
    return true;
}

bool decode(std::string_view bytes, CommandRequest& out, std::string& error) {
    Reader r(bytes, error);
    CommandRequest m;
    if (!r.type(Type::CommandRequest) || !r.u64(m.seq) || !r.str(m.command) ||
        !r.i32(m.target) || !r.str(m.argument) || !r.done()) {
        return false;
    }
    out = std::move(m);
    return true;
}

bool decode(std::string_view bytes, ParameterChange& out, std::string& error) {
    Reader r(bytes, error);
    ParameterChange m;
    if (!r.type(Type::ParameterChange) || !r.u64(m.seq) || !r.u32(m.track) ||
        !r.enumeration(m.param, kLastParam) || !r.f32(m.value) ||
        !r.enumeration(m.gesture, kLastGesture) || !r.u64(m.id) || !r.done()) {
        return false;
    }
    out = m;
    return true;
}

bool decode(std::string_view bytes, ModelRequest& out, std::string& error) {
    Reader r(bytes, error);
    ModelRequest m;
    if (!r.type(Type::ModelRequest) || !r.u64(m.seq) ||
        !r.enumeration(m.action, kLastAction) || !r.str(m.op, kMaxModelBytes) ||
        !r.done()) {
        return false;
    }
    out = std::move(m);
    return true;
}

bool decode(std::string_view bytes, CommandReply& out, std::string& error) {
    Reader r(bytes, error);
    CommandReply m;
    if (!r.type(Type::CommandReply) || !r.u64(m.seq) ||
        !r.enumeration(m.result, kLastDispatchResult) ||
        // Not the text cap: agent.read answers with a whole session file.
        !r.str(m.message, kMaxModelBytes) ||
        !r.u64(m.restored_from_autosave_at) || !r.done()) {
        return false;
    }
    out = std::move(m);
    return true;
}

bool decode(std::string_view bytes, EngineEvent& out, std::string& error) {
    Reader r(bytes, error);
    EngineEvent m;
    if (!r.type(Type::EngineEvent) || !r.enumeration(m.kind, kLastEvent) ||
        !r.i32(m.track) || !r.u64(m.frame) || !r.u64(m.insert) || !r.str(m.text) ||
        !r.u32(m.flags) || !r.done()) {
        return false;
    }
    if (m.kind == EventKind::Latency) {
        if ((m.flags & ~0xFFFFu) != 0 ||
            static_cast<uint32_t>(latency_source(m.flags)) > kLastLatencySource ||
            static_cast<uint32_t>(latency_status(m.flags)) > kLastLatencyStatus) {
            error = "a latency event with flags " + std::to_string(m.flags) +
                    " this version does not define";
            return false;
        }
    } else if (m.kind == EventKind::Bounce) {
        if (m.flags > kLastBounceState) {
            error = "a bounce event in state " + std::to_string(m.flags) +
                    " this version does not define";
            return false;
        }
    } else if (m.kind == EventKind::Consolidate) {
        if (m.flags > kConsolidateCancelled) {
            error = "a consolidate event in state " + std::to_string(m.flags) +
                    " this version does not define";
            return false;
        }
    } else if (m.kind == EventKind::Bounce) {
        if (m.flags > kLastBounceState) {
            error = "a bounce event in state " + std::to_string(m.flags) +
                    " this version does not define";
            return false;
        }
    } else if (m.kind == EventKind::Render) {
        if (m.flags > static_cast<uint32_t>(RenderState::Cancelled)) {
            error = "a render event in state " + std::to_string(m.flags) +
                    " this version does not define";
            return false;
        }
    } else if (m.kind == EventKind::PluginEditor) {
        error = plugin_editor_event_problem(m);
        if (!error.empty()) return false;
    } else if (m.kind == EventKind::AudioDevices) {
        error = audio_device_event_problem(m);
        if (!error.empty()) return false;
    } else if (m.kind == EventKind::AudioOutput) {
        error = audio_output_event_problem(m);
        if (!error.empty()) return false;
    } else if (m.kind == EventKind::LoopPreviewEnded) {
        error = loop_preview_event_problem(m);
        if (!error.empty()) return false;
    } else if (m.kind == EventKind::LtcSync) {
        error = ltc_sync_event_problem(m);
        if (!error.empty()) return false;
    } else if (m.kind == EventKind::DeviceSet) {
        error = device_set_event_problem(m);
        if (!error.empty()) return false;
    } else if (m.kind == EventKind::MissingMedia) {
        error = missing_media_event_problem(m);
        if (!error.empty()) return false;
    } else if (m.kind == EventKind::AgentAudit || m.kind == EventKind::AgentState) {
        error = agent_event_problem(m);
        if (!error.empty()) return false;
    } else if (m.kind == EventKind::InterfaceCommand) {
        error = interface_command_event_problem(m);
        if (!error.empty()) return false;
    } else if ((m.flags & ~kEventFlags) != 0) {
        error = "an event with flags " + std::to_string(m.flags) + " this version does not define";
        return false;
    }
    out = std::move(m);
    return true;
}

bool decode(std::string_view bytes, ModelUpdate& out, std::string& error) {
    Reader r(bytes, error);
    ModelUpdate m;
    if (!r.type(Type::ModelUpdate) || !r.enumeration(m.kind, kLastUpdate) ||
        !r.u64(m.revision) || !r.u64(m.undo_floor) || !r.u64(m.next_id) ||
        !r.str(m.bytes, kMaxModelBytes) || !r.str(m.label, kMaxModelBytes) ||
        !r.u64(m.part_count) || !r.u64(m.part_bytes) || !r.done()) {
        return false;
    }
    out = std::move(m);
    return true;
}

bool decode(std::string_view bytes, PluginParameterChange& out, std::string& error) {
    Reader r(bytes, error);
    PluginParameterChange m;
    if (!r.type(Type::PluginParameterChange) || !r.u64(m.seq) || !r.u64(m.insert) ||
        !r.str(m.key, kMaxParamKeyBytes) || !r.f32(m.value) || !r.done()) {
        return false;
    }
    out = std::move(m);
    return true;
}

bool decode(std::string_view bytes, PluginCatalog& out, std::string& error) {
    Reader r(bytes, error);
    PluginCatalog m;
    uint32_t plugins = 0;
    if (!r.type(Type::PluginCatalog) || !r.u64(m.generation) ||
        !r.count(plugins, kMaxCatalogPlugins, "plugins")) {
        return false;
    }
    for (uint32_t i = 0; i < plugins; ++i) {
        PluginInfo p;
        uint32_t params = 0;
        if (!r.enumeration(p.format, kLastFormat) || !r.str(p.id) || !r.str(p.name) ||
            !r.str(p.vendor) || !r.str(p.version) ||
            !r.list(p.categories, kMaxPluginCategories) || !r.u32(p.inputs) || !r.u32(p.outputs) ||
            !r.u32(p.key_inputs) || !r.flag(p.usable) || !r.str(p.refusal) || !r.flag(p.has_editor) ||
            !r.enumeration(p.bridge, kLastBridge) || !r.count(params, kMaxPluginParams, "parameters")) {
            return false;
        }
        for (uint32_t k = 0; k < params; ++k) {
            PluginParam q;
            if (!r.u32(q.index) || !r.str(q.key, kMaxParamKeyBytes) || !r.str(q.name) ||
                !r.f32(q.min) || !r.f32(q.max) || !r.f32(q.default_value) || !r.u32(q.flags) ||
                !r.str(q.unit) || !r.u32(q.steps) || !r.list(q.labels, kMaxParamLabels) ||
                !r.str(q.section, kMaxParamSectionBytes) || !r.u32(q.widget) ||
                !r.str(q.curve_source, kMaxParamKeyBytes)) {
                return false;
            }
            const std::string where = p.name + " parameter " + std::to_string(k);
            if (q.index != k) {
                return r.fail(where + " has dense index " + std::to_string(q.index));
            }
            // Written so that NaN fails it.
            if (!(std::isfinite(q.min) && std::isfinite(q.max) && q.min <= q.max &&
                  q.default_value >= q.min && q.default_value <= q.max)) {
                return r.fail(where + " has a range that is not finite, inverted, or does not"
                                      " hold its default");
            }
            if ((q.flags & ~kKnownParamFlags) != 0) {
                return r.fail(where + " has flags this version does not define");
            }
            if (q.steps == 1) {
                return r.fail(where + " has 1 step; a stepped parameter takes at least 2");
            }
            if (!q.labels.empty() && q.labels.size() != q.steps) {
                return r.fail(where + " has " + std::to_string(q.labels.size()) +
                              " labels for " + std::to_string(q.steps) + " steps");
            }
            if (q.widget > kLastWidget) {
                return r.fail(where + " has a widget this version does not define");
            }
            if (q.widget == static_cast<uint32_t>(PluginWidget::Switch) && q.steps != 2) {
                return r.fail(where + " is a switch with " + std::to_string(q.steps) + " steps");
            }
            if (q.widget == static_cast<uint32_t>(PluginWidget::Choice) && q.steps < 2) {
                return r.fail(where + " is a choice with " + std::to_string(q.steps) + " steps");
            }
            p.params.push_back(std::move(q));
        }
        uint32_t meters = 0, curves = 0;
        if (!r.count(meters, kMaxPluginMeters, "meters")) return false;
        for (uint32_t k = 0; k < meters; ++k) {
            PluginMeterInfo t;
            if (!r.u32(t.slot) || !r.str(t.id, kMaxParamKeyBytes) || !r.str(t.name) ||
                !r.str(t.unit) || !r.u32(t.kind) || !r.f32(t.min) || !r.f32(t.max) ||
                !r.u32(t.channel)) {
                return false;
            }
            const std::string where = p.name + " meter " + std::to_string(k);
            if (t.slot != k) return r.fail(where + " has slot " + std::to_string(t.slot));
            if (t.kind > kLastMeterKind) {
                return r.fail(where + " has a kind this version does not define");
            }
            if (!(std::isfinite(t.min) && std::isfinite(t.max) && t.min <= t.max)) {
                return r.fail(where + " has a range that is not finite or is inverted");
            }
            for (const PluginMeterInfo& each : p.meters) {
                if (each.id == t.id) return r.fail(where + " repeats the id " + t.id);
            }
            p.meters.push_back(std::move(t));
        }
        if (!r.count(curves, kMaxPluginCurves, "curves")) return false;
        for (uint32_t k = 0; k < curves; ++k) {
            PluginCurveInfo t;
            if (!r.u32(t.slot) || !r.str(t.id, kMaxParamKeyBytes) || !r.str(t.name) ||
                !r.str(t.x_unit) || !r.str(t.y_unit) || !r.u32(t.points) || !r.flag(t.x_log) ||
                !r.f32(t.x_min) || !r.f32(t.x_max) || !r.f32(t.y_min) || !r.f32(t.y_max)) {
                return false;
            }
            const std::string where = p.name + " curve " + std::to_string(k);
            if (t.slot != k) return r.fail(where + " has slot " + std::to_string(t.slot));
            if (t.points < 2 || t.points > kMaxCurvePoints) {
                return r.fail(where + " has " + std::to_string(t.points) + " points");
            }
            if (!(std::isfinite(t.x_min) && std::isfinite(t.x_max) && t.x_min < t.x_max &&
                  std::isfinite(t.y_min) && std::isfinite(t.y_max) && t.y_min <= t.y_max) ||
                (t.x_log && t.x_min <= 0.0f)) {
                return r.fail(where + " has an axis range that is not finite, inverted, or"
                                      " not positive on a log axis");
            }
            for (const PluginCurveInfo& each : p.curves) {
                if (each.id == t.id) return r.fail(where + " repeats the id " + t.id);
            }
            p.curves.push_back(std::move(t));
        }
        for (const PluginParam& q : p.params) {
            if (q.curve_source.empty()) continue;
            bool found = false;
            for (const PluginCurveInfo& c : p.curves) found = found || c.id == q.curve_source;
            if (!found) {
                return r.fail(p.name + " parameter " + q.name + " names the curve " +
                              q.curve_source + ", which the plugin does not publish");
            }
        }
        PluginBandLayout& l = p.layout;
        uint32_t named = 0;
        if (!r.u32(l.kind) || !r.str(l.count_param, kMaxParamKeyBytes) || !r.u32(l.count_base) ||
            !r.list(l.crossovers, kMaxLayoutBands) || !r.list(l.prefixes, kMaxLayoutBands) ||
            !r.list(l.gr_meters, kMaxLayoutBands) ||
            !r.count(named, kMaxLayoutBands, "band names")) {
            return false;
        }
        l.names.resize(named);
        for (PluginBandNames& n : l.names)
            if (!r.u32(n.count) || !r.list(n.names, kMaxLayoutBands)) return false;
        if (!r.str(l.curve, kMaxParamKeyBytes)) return false;
        PluginTrimLayout& t = l.trim;
        for (std::string* f : {&t.depth_param, &t.range_param, &t.low_param, &t.high_param,
                               &t.ceiling_param, &t.applied_curve, &t.excess_curve,
                               &t.sat_meter, &t.rms_meter})
            if (!r.str(*f, kMaxParamKeyBytes)) return false;
        if (!r.u32(t.bars) || !r.str(t.target_slot, kMaxParamKeyBytes)) return false;
        if (!r.flag(p.widen)) return false;
        if (std::string why = band_layout_problem(p); !why.empty()) return r.fail(why);
        if (std::string why = meter_channel_problem(p); !why.empty()) return r.fail(why);
        m.plugins.push_back(std::move(p));
    }
    if (!r.done()) return false;
    out = std::move(m);
    return true;
}

bool decode_into(std::string_view bytes, Inbox& inbox, std::string& error) {
    Type type{};
    if (!peek_type(bytes, type)) {
        error = "an empty message";
        return false;
    }
    switch (type) {
        case Type::CommandReply: {
            CommandReply m;
            if (!decode(bytes, m, error)) return false;
            inbox.replies.push_back(std::move(m));
            return true;
        }
        case Type::EngineEvent: {
            EngineEvent m;
            if (!decode(bytes, m, error)) return false;
            inbox.events.push_back(std::move(m));
            return true;
        }
        case Type::ModelUpdate: {
            ModelUpdate m;
            if (!decode(bytes, m, error)) return false;
            inbox.model.push_back(std::move(m));
            return true;
        }
        case Type::PluginCatalog: {
            PluginCatalog m;
            if (!decode(bytes, m, error)) return false;
            inbox.catalogs.push_back(std::move(m));
            return true;
        }
        case Type::PluginTelemetry: {
            PluginTelemetry m;
            if (!decode(bytes, m, error)) return false;
            inbox.telemetry.push_back(std::move(m));
            return true;
        }
        case Type::EngineSettingsReport: {
            EngineSettingsReport m;
            if (!decode(bytes, m, error)) return false;
            inbox.settings.push_back(std::move(m));
            return true;
        }
        case Type::BalanceSpectra: {
            BalanceSpectra m;
            if (!decode(bytes, m, error)) return false;
            inbox.balance.push_back(std::move(m));
            return true;
        }
        case Type::Hello:
        case Type::CommandRequest:
        case Type::ParameterChange:
        case Type::ModelRequest:
        case Type::PluginParameterChange:
        case Type::EngineSettingsSet:
            break;
    }
    error = "message type " + std::to_string(static_cast<unsigned>(type)) +
            " is not one an engine sends to a client";
    return false;
}

std::string encode_save(std::string_view file, std::string_view session) {
    std::string out;
    out.reserve(file.size() + 1 + session.size());
    out.append(file.data(), file.size());
    out.push_back('\0');
    out.append(session.data(), session.size());
    return out;
}

bool decode_save(std::string_view op, std::string& file, std::string& session,
                 std::string& error) {
    const std::size_t end = op.find('\0');
    if (end == std::string_view::npos) {
        error = "a save that names no session file";
        return false;
    }
    if (end == 0 || end > kMaxSavePath) {
        error = "a save whose path is empty or over " + std::to_string(kMaxSavePath) + " bytes";
        return false;
    }
    file.assign(op.data(), end);
    session.assign(op.data() + end + 1, op.size() - end - 1);
    return true;
}

std::string encode_save_as(std::string_view file, uint32_t flags, std::string_view session) {
    const std::string number = std::to_string(flags);
    std::string out;
    out.reserve(file.size() + number.size() + 2 + session.size());
    out.append(file.data(), file.size());
    out.push_back('\0');
    out += number;
    out.push_back('\0');
    out.append(session.data(), session.size());
    return out;
}

bool decode_save_as(std::string_view op, std::string& file, uint32_t& flags, std::string& session,
                    std::string& error) {
    std::string rest;
    if (!decode_save(op, file, rest, error)) return false;
    const std::size_t end = rest.find('\0');
    if (end == std::string::npos || end == 0 || end > 10) {
        error = "a save as that carries no flags";
        return false;
    }
    uint64_t value = 0;
    for (std::size_t i = 0; i < end; ++i) {
        if (rest[i] < '0' || rest[i] > '9') {
            error = "a save as whose flags are not a number";
            return false;
        }
        value = value * 10 + static_cast<uint64_t>(rest[i] - '0');
    }
    if ((value & ~static_cast<uint64_t>(kSaveAsFlags)) != 0) {
        error = "a save as with flags this engine does not know (" + rest.substr(0, end) + ")";
        return false;
    }
    flags = static_cast<uint32_t>(value);
    session = rest.substr(end + 1);
    return true;
}

std::string encode_load(std::string_view file, std::string_view load) {
    return encode_save(file, load);
}

bool decode_load(std::string_view op, std::string& file, std::string_view& load,
                 std::string& error) {
    const std::size_t end = op.find('\0');
    if (end == std::string_view::npos) {
        error = "a session open that names no session file (protocol 16 carries its path)";
        return false;
    }
    if (end > kMaxSavePath) {
        error = "a session open whose path is over " + std::to_string(kMaxSavePath) + " bytes";
        return false;
    }
    const std::string_view restore = kLoadRestoreAutosavePrefix;
    if (op.compare(0, restore.size(), restore) == 0) {
        // Never opened as a plain Load: the file would open without the
        // restore its sender asked for (ADR-0303).
        error = "a restore from autosave that this engine does not perform";
        return false;
    }
    file.assign(op.data(), end);
    load = op.substr(end + 1);
    return true;
}

std::string version_mismatch(uint32_t protocol_version, uint32_t state_layout_version,
                             uint32_t client_protocol_version,
                             uint32_t client_state_layout_version) {
    std::string why;
    if (protocol_version != client_protocol_version) {
        why = "the engine speaks control protocol version " +
              std::to_string(protocol_version) + " and this interface speaks version " +
              std::to_string(client_protocol_version);
    }
    if (state_layout_version != client_state_layout_version) {
        if (!why.empty()) why += ", and ";
        why += "the engine's state block is layout version " +
               std::to_string(state_layout_version) + " where this interface reads version " +
               std::to_string(client_state_layout_version);
    }
    if (!why.empty()) {
        why = "refusing to connect: " + why +
              "; install an interface and an engine from the same build";
    }
    return why;
}

namespace {

void put_u32(std::string& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}

uint32_t get_u32(std::string_view in, std::size_t at) {
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) {
        v |= static_cast<uint32_t>(static_cast<uint8_t>(in[at + i])) << (8 * i);
    }
    return v;
}

}  // namespace

bool split_frames(std::string_view message, std::vector<std::string>& frames,
                  std::string& error) {
    if (message.empty()) {
        error = "an empty message has nothing to send";
        return false;
    }
    if (message.size() > kMaxMessageBytes) {
        error = "a message of " + std::to_string(message.size()) + " bytes, over the cap of " +
                std::to_string(kMaxMessageBytes);
        return false;
    }
    constexpr std::size_t kRoom = kMaxFrameBytes - kFrameHeaderBytes;
    for (std::size_t at = 0; at < message.size(); at += kRoom) {
        const std::size_t n = std::min(kRoom, message.size() - at);
        std::string f;
        f.reserve(kFrameHeaderBytes + n);
        put_u32(f, static_cast<uint32_t>(message.size()));
        put_u32(f, static_cast<uint32_t>(at));
        f.append(message.data() + at, n);
        frames.push_back(std::move(f));
    }
    return true;
}

Reassembler::Result Reassembler::fail(std::string& error, std::string why) {
    error = std::move(why);
    partial_.clear();
    partial_.shrink_to_fit();
    expected_ = 0;
    return Result::Error;
}

Reassembler::Result Reassembler::add(std::string_view frame, std::string& message,
                                     std::string& error) {
    if (frame.size() > kMaxFrameBytes) {
        return fail(error, "a frame of " + std::to_string(frame.size()) + " bytes, over the " +
                               std::to_string(kMaxFrameBytes) + " a frame may be");
    }
    if (frame.size() < kFrameHeaderBytes) {
        return fail(error, "a frame shorter than its " + std::to_string(kFrameHeaderBytes) +
                               "-byte header");
    }
    const std::size_t total = get_u32(frame, 0);
    const std::size_t offset = get_u32(frame, 4);
    const std::size_t n = frame.size() - kFrameHeaderBytes;
    if (total == 0) return fail(error, "a frame of an empty message");
    if (total > kMaxMessageBytes) {
        return fail(error, "a message of " + std::to_string(total) + " bytes, over the cap of " +
                               std::to_string(kMaxMessageBytes));
    }
    if (n == 0) return fail(error, "a frame that carries nothing");
    if (offset != partial_.size()) {
        return fail(error, "a frame at offset " + std::to_string(offset) + " where offset " +
                               std::to_string(partial_.size()) + " was expected");
    }
    if (expected_ != 0 && total != expected_) {
        return fail(error, "a frame of a " + std::to_string(total) +
                               " bytes message in the middle of a " +
                               std::to_string(expected_) + " bytes one");
    }
    if (offset + n > total) {
        return fail(error, "a frame that runs past the end of its " + std::to_string(total) +
                               "-byte message");
    }
    expected_ = total;
    partial_.append(frame.data() + kFrameHeaderBytes, n);
    if (partial_.size() < expected_) return Result::Partial;
    message.swap(partial_);
    partial_.clear();
    expected_ = 0;
    return Result::Complete;
}

}  // namespace sonora::api::wire
