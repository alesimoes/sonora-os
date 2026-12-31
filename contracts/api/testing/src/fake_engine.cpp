// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/fake_engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <limits>
#include <optional>
#include <utility>
#include <variant>

#include "sonora/api/chain_width.h"
#include "sonora/api/consolidate_argument.h"
#include "sonora/api/elastic.h"
#include "sonora/api/varispeed.h"
#include "sonora/api/wire.h"
#include "sonora/frame_text.h"
#include "sonora/model/preset_step.h"
#include "sonora/model/click_strip_edit.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/record_arm.h"
#include "sonora/model/replication.h"
#include "sonora/model/sequence_file.h"
#include "sonora/model/session_file.h"

namespace sonora::api::testing {

namespace {

static_assert(kInsertSlots == model::kInsertSlots,
              "the state block has a slot for every insert slot the model has");
static_assert(static_cast<uint32_t>(PluginFormat::Lv2) ==
                      static_cast<uint32_t>(model::PluginFormat::Lv2) &&
                  static_cast<uint32_t>(PluginFormat::Vst3) ==
                      static_cast<uint32_t>(model::PluginFormat::Vst3),
              "the catalog and the model spell the formats alike");

std::string number(float v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%g", static_cast<double>(v));
    return buf;
}

const PluginInfo* find_plugin(const std::vector<PluginInfo>& catalog, model::PluginFormat format,
                              const std::string& id) {
    for (const PluginInfo& p : catalog) {
        if (static_cast<uint32_t>(p.format) == static_cast<uint32_t>(format) && p.id == id) {
            return &p;
        }
    }
    return nullptr;
}

const model::TrackEdit* track_by_id(const model::Snapshot& s, model::Id id) {
    for (const auto& t : s.edit->tracks) {
        if (t->id == id) return t.get();
    }
    return nullptr;
}

const model::Insert* find_insert(const model::Snapshot& s, model::Id id,
                                 const model::TrackEdit** on = nullptr) {
    for (const auto& t : s.edit->tracks) {
        for (const model::Insert& in : t->inserts) {
            if (in.id != id) continue;
            if (on != nullptr) *on = t.get();
            return &in;
        }
    }
    return nullptr;
}

// What validation refuses before a host is started (ADR-0012 §7.1): a
// plugin not installed, one the scan refused, one whose channels do not
// map to the track's.
InsertShape shape_of(const std::vector<PluginInfo>& catalog, const model::PluginRef& ref) {
    const PluginInfo* p = find_plugin(catalog, ref.format, ref.id);
    return p == nullptr ? InsertShape{} : InsertShape{p->inputs, p->outputs, p->widen};
}

// ADR-0367, as the engine judges it: the plug-in at `slot` of `t`'s chain
// (`replaced` taken out), by the width the chain has there. Without `t`
// (an insert moved onto a track), at the track's own width.
std::string hostable(const std::vector<PluginInfo>& catalog, const model::PluginRef& ref,
                     uint16_t channels, const model::TrackEdit* t = nullptr, std::uint8_t slot = 0,
                     model::Id replaced = 0) {
    const PluginInfo* p = find_plugin(catalog, ref.format, ref.id);
    if (p == nullptr) return "no plugin " + ref.id + " is installed";
    if (!p->usable) return p->name + " cannot be used: " + p->refusal;
    const InsertShape shape{p->inputs, p->outputs, p->widen};
    std::vector<InsertShape> before, after;
    std::size_t at = 0;
    bool placed = false;
    if (t != nullptr) {
        std::vector<const model::Insert*> others;
        for (const model::Insert& in : t->inserts)
            if (in.active && in.id != replaced) others.push_back(&in);
        std::sort(others.begin(), others.end(),
                  [](const model::Insert* a, const model::Insert* b) { return a->slot < b->slot; });
        for (const model::Insert* in : others) {
            if (!placed && in->slot >= slot) {
                at = after.size();
                after.push_back(shape);
                placed = true;
            }
            before.push_back(shape_of(catalog, in->plugin));
            after.push_back(before.back());
        }
    }
    if (!placed) {
        at = after.size();
        after.push_back(shape);
    }
    const ChainWidth now = chain_width(channels, before);
    const ChainWidth then = chain_width(channels, after);
    if (then.refused < 0 || now.refused >= 0) return {};
    if (channels == 1 && shape_widens(shape) && then.widened_at >= 0 && std::size_t(then.widened_at) != at)
        return p->name + " makes a mono track stereo, and another insert on it already does; one insert per "
                         "chain widens a mono track";
    if (std::size_t(then.refused) != at)
        return p->name + " makes this mono track stereo before an insert that already does; one insert per "
                         "chain widens a mono track";
    const uint16_t width = at == 0 ? channels : then.widths[at - 1];
    return p->name + " has " + std::to_string(p->inputs) + " in and " + std::to_string(p->outputs) +
           " out; the track has " + std::to_string(width) + (width == 1 ? " channel" : " channels");
}

// Empty when the operation is not an insert operation or can be hosted;
// apply() names whatever else is wrong with it.
std::string insert_refusal(const model::Snapshot& s, const std::vector<PluginInfo>& catalog,
                           model::MemberRef op) {
    if (const auto* a = op.get_if<model::AddInsert>()) {
        const model::TrackEdit* t = track_by_id(s, a->track);
        return t == nullptr ? std::string() : hostable(catalog, a->plugin, t->channels, t, a->slot);
    }
    if (const auto* r = op.get_if<model::ReplaceInsert>()) {
        const model::TrackEdit* t = nullptr;
        const model::Insert* old = find_insert(s, r->insert, &t);
        if (old == nullptr) return {};
        return hostable(catalog, r->plugin, t->channels, t, old->slot, r->insert);
    }
    if (const auto* m = op.get_if<model::MoveInsert>()) {
        const model::TrackEdit* from = nullptr;
        const model::Insert* in = find_insert(s, m->insert, &from);
        const model::TrackEdit* to = track_by_id(s, m->to_track);
        if (in == nullptr || to == nullptr || to == from) return {};
        // A missing plugin moves as it is; it is out of the chain anyway.
        if (find_plugin(catalog, in->plugin.format, in->plugin.id) == nullptr) return {};
        return hostable(catalog, in->plugin, to->channels);
    }
    return {};
}

// engine/control's edit_transport_field() and take_punch_refusal():
// one field edited on the authority's document, and a punch range change
// refused while a take runs.
bool edit_transport_field(const std::string& id, model::Transport& tr, uint32_t rate,
                          const std::string& argument, std::string& why) {
    if (id == "transport.punch_selection") {
        if (argument.empty()) {
            why = "no selection to set the punch range from; select a range first";
            return false;
        }
        if (tr.loop_record) {
            why = "loop record is on, and a take cannot both loop and punch; turn Loop Record "
                  "off first";
            return false;
        }
        uint64_t from = 0;
        uint64_t to = 0;
        if (!parse_play_range(argument, from, to, why)) return false;
        tr.punch = {{static_cast<model::Frames>(from), static_cast<model::Frames>(to)}};
        return true;
    }
    if (id == "transport.clear_punch") {
        if (tr.punch[1] <= tr.punch[0]) {
            why = "no punch range to clear";
            return false;
        }
        tr.punch = {{0, 0}};
        return true;
    }
    // ADR-0043: three record switches, flipped one each. Input Only is a
    // monitor decision and may change under a take; the other two change how
    // the next take starts (take_punch_refusal()).
    if (id == "transport.toggle_input_only") {
        tr.input_only = !tr.input_only;
        return true;
    }
    if (id == "transport.toggle_pre_post_roll") {
        tr.rolls_on = !tr.rolls_on;
        return true;
    }
    if (id == "transport.toggle_quick_punch") {
        tr.quick_punch = !tr.quick_punch;
        return true;
    }
    const bool pre = id == "transport.set_pre_roll";
    if (argument.empty()) {
        why = pre ? "no pre-roll given" : "no post-roll given";
        return false;
    }
    uint64_t frames = 0;
    if (!parse_locate_frame(argument, frames, why)) return false;
    const uint64_t most = static_cast<uint64_t>(model::kMaxRollSeconds) * rate;
    if (frames > most) {
        why = std::string(pre ? "a pre-roll" : "a post-roll") + " goes up to " +
              std::to_string(model::kMaxRollSeconds) + " seconds (" + std::to_string(most) +
              " frames at " + std::to_string(rate) + " Hz); " + argument + " is past that";
        return false;
    }
    (pre ? tr.pre_roll : tr.post_roll) = static_cast<model::Frames>(frames);
    return true;
}

std::string take_punch_refusal(const model::Transport& was, const model::Transport& now) {
    if (now.quick_punch != was.quick_punch || now.rolls_on != was.rolls_on) {
        return "a take is recording; the record mode changes after Stop";
    }
    if (now.punch == was.punch) return {};
    return "a take is recording; the punch range changes after Stop";
}

PluginParam param(uint32_t index, const char* key, const char* name, float min, float max,
                  float def, uint32_t flags, const char* unit = "", uint32_t steps = 0,
                  std::vector<std::string> labels = {}) {
    PluginParam p;
    p.index = index;
    p.key = key;
    p.name = name;
    p.min = min;
    p.max = max;
    p.default_value = def;
    p.flags = flags;
    p.unit = unit;
    p.steps = steps;
    p.labels = std::move(labels);
    return p;
}

std::string slot_name(uint8_t slot) { return std::string(1, static_cast<char>('A' + slot)); }

uint64_t steady_ns() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

constexpr double kPi = 3.14159265358979323846;

ModelUpdate to_wire(const model::ReplicationUpdate& u) {
    ModelUpdate m;
    switch (u.kind) {
        case model::ReplicationUpdate::Kind::Op: m.kind = ModelUpdateKind::Op; break;
        case model::ReplicationUpdate::Kind::Undo: m.kind = ModelUpdateKind::Undo; break;
        case model::ReplicationUpdate::Kind::Redo: m.kind = ModelUpdateKind::Redo; break;
        case model::ReplicationUpdate::Kind::Snapshot: m.kind = ModelUpdateKind::Snapshot; break;
        case model::ReplicationUpdate::Kind::SnapshotHeader:
            m.kind = ModelUpdateKind::SnapshotHeader;
            break;
        case model::ReplicationUpdate::Kind::SnapshotPart:
            m.kind = ModelUpdateKind::SnapshotPart;
            break;
    }
    m.part_count = u.part_count;
    m.part_bytes = u.part_bytes;
    m.revision = u.revision;
    m.undo_floor = u.undo_floor;
    m.next_id = u.next_id;
    m.bytes = u.bytes;
    m.label = u.label;
    return m;
}

}  // namespace

std::vector<std::string> fake_output_names(uint32_t outputs) {
    std::vector<std::string> names;
    for (uint32_t i = 0; i < outputs; ++i) {
        if (i < 10) {
            names.push_back("Line Out " + std::to_string(i + 1));
        } else if (i < 12) {
            names.push_back(i == 10 ? "Phones L" : "Phones R");
        } else {
            names.push_back("ADAT " + std::to_string(i - 11));
        }
    }
    return names;
}

std::vector<PluginInfo> fake_catalog() {
    std::vector<PluginInfo> c(7);
    c[0].format = PluginFormat::Lv2;
    c[0].id = "urn:sonora:fake:gain";
    c[0].name = "Fake Gain";
    c[0].vendor = "Sonora";
    c[0].version = "1.0.0";
    c[0].categories = {"Utility"};
    c[0].inputs = c[0].outputs = 1;
    c[0].params = {param(0, "gain", "Gain", -24.0f, 24.0f, 0.0f, kParamAutomatable, "dB"),
                   param(1, "invert", "Invert", 0.0f, 1.0f, 0.0f,
                         kParamAutomatable | kParamToggle, "", 2)};

    c[1].format = PluginFormat::Lv2;
    c[1].id = "urn:sonora:fake:limiter-stereo";
    c[1].name = "Fake Limiter Stereo";
    c[1].vendor = "Sonora";
    c[1].version = "1.0.0";
    c[1].categories = {"Dynamics", "Limiter"};
    c[1].inputs = c[1].outputs = 2;
    c[1].params = {param(0, "ceiling", "Ceiling", -12.0f, 0.0f, -1.0f, kParamAutomatable, "dB"),
                   param(1, "release", "Release", 0.001f, 1.0f, 0.05f,
                         kParamAutomatable | kParamLogarithmic, "s")};

    c[2].format = PluginFormat::Vst3;
    c[2].id = "534F4E4F524146414B45434F4D503031";
    c[2].name = "Fake Compressor";
    c[2].vendor = "Sonora";
    c[2].version = "2.1.0";
    c[2].categories = {"Fx", "Dynamics"};
    c[2].inputs = c[2].outputs = 1;
    c[2].has_editor = true;
    c[2].key_inputs = 1;   // ADR-0058: the compressor takes a side-chain key
    // A Windows build through yabridge (ADR-0017 Y2), so an interface's
    // "Windows (Wine)" tag has something to show against the fake.
    c[2].bridge = PluginBridge::Yabridge;
    c[2].params = {param(0, "0", "Threshold", 0.0f, 1.0f, 0.5f, kParamAutomatable, "dB"),
                   param(1, "1", "Ratio", 0.0f, 1.0f, 0.25f, kParamAutomatable),
                   param(2, "7", "Mode", 0.0f, 1.0f, 0.0f, kParamAutomatable | kParamEnum, "", 3,
                         {"Peak", "RMS", "Feedback"})};
    // ADR-0057: a compressor that groups its controls, says how to draw them,
    // and publishes gain reduction, levels and its transfer curve.
    c[2].params[0].section = "Compressor";
    c[2].params[0].widget = static_cast<uint32_t>(PluginWidget::Knob);
    c[2].params[1].section = "Compressor";
    c[2].params[1].widget = static_cast<uint32_t>(PluginWidget::Knob);
    c[2].params[1].curve_source = "transfer";
    c[2].params[2].section = "Detector";
    c[2].params[2].widget = static_cast<uint32_t>(PluginWidget::Choice);
    c[2].meters = {
        {0, "gr", "Gain reduction", "dB", static_cast<uint32_t>(PluginMeterKind::GainReduction),
         0.0f, 24.0f},
        {1, "in", "Input", "dB", static_cast<uint32_t>(PluginMeterKind::InputLevel), -60.0f, 6.0f},
        {2, "out", "Output", "dB", static_cast<uint32_t>(PluginMeterKind::OutputLevel), -60.0f,
         6.0f}};
    c[2].curves = {{0, "transfer", "Transfer", "dB", "dB", 128, false, -60.0f, 0.0f, -60.0f, 0.0f}};

    // native.editors (ADR-0057): an EQ with bands in sections and a response
    // curve, a cabinet and a reverb that group their controls and publish
    // levels. What the editor draws from, each without a hand-made panel.
    const uint32_t kAuto = kParamAutomatable;
    const auto widget = [](PluginParam& p, const char* section, PluginWidget w,
                           const char* curve = "") {
        p.section = section;
        p.widget = static_cast<uint32_t>(w);
        p.curve_source = curve;
    };
    c[4].format = PluginFormat::Lv2;
    c[4].id = "urn:sonora:fake:eq";
    c[4].name = "Fake EQ";
    c[4].vendor = "Sonora";
    c[4].version = "1.0.0";
    c[4].categories = {"EQ"};
    c[4].inputs = c[4].outputs = 1;
    c[4].params = {
        param(0, "low_on", "Low shelf", 0.0f, 1.0f, 1.0f, kAuto | kParamToggle, "", 2),
        param(1, "low_freq", "Frequency", 20.0f, 2000.0f, 100.0f, kAuto | kParamLogarithmic, "Hz"),
        param(2, "low_gain", "Gain", -24.0f, 24.0f, 3.0f, kAuto, "dB"),
        param(3, "b1_on", "Bell 1", 0.0f, 1.0f, 1.0f, kAuto | kParamToggle, "", 2),
        param(4, "b1_freq", "Frequency", 20.0f, 20000.0f, 400.0f, kAuto | kParamLogarithmic, "Hz"),
        param(5, "b1_gain", "Gain", -24.0f, 24.0f, -4.0f, kAuto, "dB"),
        param(6, "b1_q", "Q", 0.1f, 18.0f, 1.2f, kAuto | kParamLogarithmic),
        param(7, "b2_on", "Bell 2", 0.0f, 1.0f, 1.0f, kAuto | kParamToggle, "", 2),
        param(8, "b2_freq", "Frequency", 20.0f, 20000.0f, 3200.0f, kAuto | kParamLogarithmic, "Hz"),
        param(9, "b2_gain", "Gain", -24.0f, 24.0f, 5.0f, kAuto, "dB"),
        param(10, "b2_q", "Q", 0.1f, 18.0f, 0.9f, kAuto | kParamLogarithmic),
        param(11, "high_on", "High shelf", 0.0f, 1.0f, 1.0f, kAuto | kParamToggle, "", 2),
        param(12, "high_freq", "Frequency", 1000.0f, 20000.0f, 10000.0f, kAuto | kParamLogarithmic, "Hz"),
        param(13, "high_gain", "Gain", -24.0f, 24.0f, 2.0f, kAuto, "dB"),
        param(14, "output", "Output", -24.0f, 24.0f, 0.0f, kAuto, "dB"),
    };
    const char* const eq_sections[] = {"Low shelf", "Low shelf", "Low shelf", "Bell 1", "Bell 1", "Bell 1",
                                       "Bell 1",    "Bell 2",    "Bell 2",    "Bell 2", "Bell 2", "High shelf",
                                       "High shelf", "High shelf", "Output"};
    for (std::size_t i = 0; i < c[4].params.size(); ++i) {
        const bool toggle = c[4].params[i].steps == 2;
        widget(c[4].params[i], eq_sections[i], toggle ? PluginWidget::Switch : PluginWidget::Knob, "response");
    }
    c[4].meters = {
        {0, "in", "Input", "dB", static_cast<uint32_t>(PluginMeterKind::InputLevel), -60.0f, 6.0f},
        {1, "out", "Output", "dB", static_cast<uint32_t>(PluginMeterKind::OutputLevel), -60.0f, 6.0f}};
    c[4].curves = {{0, "response", "Frequency response", "Hz", "dB", 128, true, 20.0f, 20000.0f, -24.0f, 24.0f}};

    c[5].format = PluginFormat::Lv2;
    c[5].id = "urn:sonora:fake:cab";
    c[5].name = "Fake Cabinet";
    c[5].vendor = "Sonora";
    c[5].version = "1.0.0";
    c[5].categories = {"Amp"};
    c[5].inputs = c[5].outputs = 1;
    c[5].params = {
        param(0, "cab", "Cabinet", 0.0f, 3.0f, 0.0f, kAuto | kParamEnum, "", 4,
              {"4x12", "2x12", "1x12", "Open"}),
        param(1, "mic", "Microphone", 0.0f, 2.0f, 0.0f, kAuto | kParamEnum, "", 3,
              {"Dynamic", "Ribbon", "Condenser"}),
        param(2, "distance", "Distance", 0.0f, 100.0f, 30.0f, kAuto, "%"),
        param(3, "axis", "Off-axis", 0.0f, 90.0f, 15.0f, kAuto, "deg"),
        param(4, "low_cut", "Low cut", 20.0f, 400.0f, 70.0f, kAuto | kParamLogarithmic, "Hz"),
        param(5, "high_cut", "High cut", 2000.0f, 20000.0f, 8000.0f, kAuto | kParamLogarithmic, "Hz"),
        param(6, "trim", "Trim", -24.0f, 12.0f, 0.0f, kAuto, "dB"),
        param(7, "mix", "Mix", 0.0f, 100.0f, 100.0f, kAuto, "%"),
    };
    {
        const char* const sections[] = {"Cabinet", "Microphone", "Microphone", "Microphone", "Filter", "Filter",
                                        "Output", "Output"};
        for (std::size_t i = 0; i < c[5].params.size(); ++i) {
            widget(c[5].params[i], sections[i], c[5].params[i].steps >= 2 ? PluginWidget::Choice : PluginWidget::Knob);
        }
    }
    c[5].meters = {
        {0, "in", "Input", "dB", static_cast<uint32_t>(PluginMeterKind::InputLevel), -60.0f, 6.0f},
        {1, "out", "Output", "dB", static_cast<uint32_t>(PluginMeterKind::OutputLevel), -60.0f, 6.0f}};

    c[6].format = PluginFormat::Lv2;
    c[6].id = "urn:sonora:fake:reverb";
    c[6].name = "Fake Reverb";
    c[6].vendor = "Sonora";
    c[6].version = "1.0.0";
    c[6].categories = {"Reverb"};
    c[6].inputs = c[6].outputs = 1;
    c[6].params = {
        param(0, "type", "Space", 0.0f, 2.0f, 1.0f, kAuto | kParamEnum, "", 3, {"Room", "Hall", "Plate"}),
        param(1, "decay", "Decay", 0.2f, 12.0f, 2.4f, kAuto | kParamLogarithmic, "s"),
        param(2, "predelay", "Pre-delay", 0.0f, 250.0f, 24.0f, kAuto, "ms"),
        param(3, "size", "Size", 0.0f, 100.0f, 60.0f, kAuto, "%"),
        param(4, "damping", "Damping", 1000.0f, 20000.0f, 6000.0f, kAuto | kParamLogarithmic, "Hz"),
        param(5, "width", "Width", 0.0f, 100.0f, 80.0f, kAuto, "%"),
        param(6, "mix", "Mix", 0.0f, 100.0f, 22.0f, kAuto, "%"),
    };
    {
        const char* const sections[] = {"Space", "Space", "Space", "Space", "Tone", "Output", "Output"};
        for (std::size_t i = 0; i < c[6].params.size(); ++i) {
            widget(c[6].params[i], sections[i], c[6].params[i].steps >= 2 ? PluginWidget::Choice : PluginWidget::Knob);
        }
    }
    c[6].meters = {
        {0, "in", "Input", "dB", static_cast<uint32_t>(PluginMeterKind::InputLevel), -60.0f, 6.0f},
        {1, "out", "Output", "dB", static_cast<uint32_t>(PluginMeterKind::OutputLevel), -60.0f, 6.0f}};
    c[3].format = PluginFormat::Lv2;
    c[3].id = "urn:sonora:fake:refused";
    c[3].name = "Fake Refused";
    c[3].vendor = "Sonora";
    c[3].version = "0.1.0";
    c[3].categories = {"Utility"};
    c[3].inputs = c[3].outputs = 1;
    c[3].usable = false;
    c[3].refusal = "it needs the instance-access feature, which no out-of-process host offers";
    return c;
}

const std::vector<std::string>& FakeEngine::engine_commands() {
    // engine/control's install_session_commands(), less app.quit, which is
    // the interface's own (ADR-0007 §5), and the recovery offer's two,
    // which its server installs. engine/control's test_control fails if
    // the two lists differ.
    static const std::vector<std::string> ids = {
        "track.arm_all",        "track.disarm_all",         "track.toggle_arm",
        "transport.locate",     "transport.play",           "transport.punch",
        "transport.record",     "transport.return_to_zero", "transport.stop",
        "transport.toggle_play", "transport.toggle_record", "transport.toggle_click",
        "transport.playback_start", "transport.playback_stop",
        "transport.toggle_count_off", "session.place_recovered", "session.leave_recovered",
        "transport.toggle_loop", "latency.measure", "latency.cancel", "latency.set", "latency.report",
        "transport.toggle_loop_record", "transport.toggle_cycle",
        "transport.cycle_selection", "transport.punch_selection", "transport.clear_punch",
        "transport.set_pre_roll", "transport.set_post_roll", "transport.record_ready", "meters.reset",
        "loudness.monitor.source", "loudness.monitor.reset",
        "balance.analysis.set", "balance.analysis.reset",
        "monitor.toggle_mute", "monitor.toggle_mono",
        "monitor.toggle_low_latency",
        "transport.toggle_input_only", "transport.toggle_pre_post_roll",
        "transport.toggle_quick_punch", "transport.varispeed",
        "click.set_level", "click.toggle_mute", "click.set_output",
        "mix.bounce", "mix.bounce_cancel", "mix.stems", "mix.render_subset", "track.freeze", "track.commit", "track.process_selection",
        "track.unfreeze", "track.render_cancel",
        "session.consolidate", "session.consolidate_cancel",
        "sample.edit", "plugin.editor.open", "plugin.editor.close",
        "audio.device.list", "audio.device.select", "audio.output.select", "sync.ltc.set",
        "plugin.graph.watch", "plugin.graph.unwatch", "plugin.retry",
    };
    return ids;
}

float FakeEngine::level_at(uint32_t ch, double t) {
    const double base_db = -42.0 + 2.0 * static_cast<double>(ch % 18);
    double db;
    if (ch < 4) {
        const double period = 0.45 + 0.1 * ch;
        const double phase = std::fmod(t + 0.07 * ch, period) / period;
        db = base_db + 24.0 * std::exp(-phase * 9.0) - 6.0;
    } else {
        db = base_db + 6.0 * std::sin(2.0 * kPi * (0.15 + 0.03 * ch) * t + ch);
    }
    if (ch == 9 && std::fmod(t, 7.0) < 0.05) db = 0.4;
    return static_cast<float>(std::pow(10.0, db / 20.0));
}

FakeEngine::FakeEngine() : FakeEngine(Config{}) {}

FakeEngine::FakeEngine(Config config) : cfg_(std::move(config)), block_(cfg_.tracks), preset_steps_(std::make_unique<model::PresetSteps>()) {
    if (!cfg_.clock) cfg_.clock = steady_ns;
    hello_.protocol_version = cfg_.protocol_version;
    hello_.state_layout_version = cfg_.state_layout_version;
    hello_.sample_rate = cfg_.sample_rate;
    hello_.buffer_frames = cfg_.buffer_frames;
    hello_.track_count = cfg_.tracks;
    for (uint32_t i = 0; i < cfg_.tracks; ++i) {
        hello_.track_names.push_back("Audio " + std::to_string(i + 1));
    }
    hello_.implemented_commands = engine_commands();
    hello_.capabilities = cfg_.capabilities;
    hello_.input_count = cfg_.tracks;
    hello_.output_count = cfg_.outputs;
    hello_.output_names =
        cfg_.output_names.empty() ? fake_output_names(cfg_.outputs) : cfg_.output_names;
    hello_.output_names.resize(cfg_.outputs);
    for (const std::string& id : cfg_.planned_commands) {
        const auto& have = hello_.implemented_commands;
        if (!is_engine_command(id) || std::find(have.begin(), have.end(), id) != have.end()) {
            continue;
        }
        planned_.push_back(id);
        hello_.implemented_commands.push_back(id);
    }
    // As engine/control: the command is installed only beside the
    // capability, so a peer reads one from the other.
    elastic_ = std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                         std::string(kCapabilityElastic)) != cfg_.capabilities.end();
    if (elastic_) hello_.implemented_commands.push_back("audio.elastic");
    loop_preview_enabled_ = std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                                      std::string(kCapabilityLoopPreview)) != cfg_.capabilities.end();
    if (loop_preview_enabled_) {
        hello_.implemented_commands.push_back(kCommandStartLoopPreview);
        hello_.implemented_commands.push_back(kCommandStopLoopPreview);
    }
    rate_switch_enabled_ = std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                                     std::string(kCapabilityEngineRate)) != cfg_.capabilities.end();
    if (rate_switch_enabled_) hello_.implemented_commands.push_back(kCommandSwitchRate);
    stereo_combine_enabled_ =
        std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                  std::string(kCapabilityStereoCombine)) != cfg_.capabilities.end();
    if (stereo_combine_enabled_) {
        hello_.implemented_commands.push_back(kCommandCombineStereo);
        hello_.implemented_commands.push_back(kCommandSplitMono);
    }
    consolidate_batch_enabled_ =
        std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                  std::string(kCapabilityConsolidateBatch)) != cfg_.capabilities.end();
    mix_assist_enabled_ = std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                                    std::string(kCapabilityMixAssist)) != cfg_.capabilities.end();
    if (mix_assist_enabled_) {
        for (const char* id : {kCommandProposeMixPlan, kCommandMixFeatures, kCommandApplyMixPlan,
                               kCommandRegisterRefStyle}) {
            hello_.implemented_commands.push_back(id);
        }
    }
    about_enabled_ = std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                               std::string(kCapabilityAbout)) != cfg_.capabilities.end();
    files_enabled_ = std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                               std::string(kCapabilityPluginFiles)) != cfg_.capabilities.end();
    unused_media_enabled_ =
        std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                  std::string(kCapabilityUnusedMedia)) != cfg_.capabilities.end();
    if (unused_media_enabled_) {
        for (const char* id : {kCommandScanUnusedMedia, kCommandUnusedMediaPage,
                               kCommandRemoveUnusedMedia,
                               kCommandListSessionTrash, kCommandRestoreTrash,
                               kCommandPurgeTrash}) {
            hello_.implemented_commands.push_back(id);
        }
    }
    mix_ab_enabled_ = mix_assist_enabled_ &&
                      std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                                std::string(kCapabilityMixAbMatch)) != cfg_.capabilities.end();
    if (mix_ab_enabled_) hello_.implemented_commands.push_back(kCommandMixPlanAb);
    folder_ = cfg_.folder;
    folder_untitled_ = cfg_.folder_untitled;
    armed_.assign(cfg_.tracks, false);
    gain_.assign(cfg_.tracks, 1.0f);
    muted_.assign(cfg_.tracks, false);
    input_monitor_.assign(cfg_.tracks, false);
    silent_.assign(cfg_.tracks, false);
    scripted_.assign(cfg_.tracks, -1.0f);
    clips_.assign(cfg_.tracks, 0);

    model::SessionSettings settings;
    settings.name = "Untitled";
    settings.session_id = model::new_session_id();
    settings.sample_rate = cfg_.sample_rate;
    document_ = std::make_unique<model::Document>(
        model::new_session_with_tracks(settings, hello_.track_names),
        model::History::kDefaultBudget, cfg_.midi_max_entries);
}

FakeEngine::~FakeEngine() = default;

uint64_t FakeEngine::now() const { return cfg_.clock(); }

uint64_t FakeEngine::playhead() const {
    if (mode_ == TransportState::Stopped) return position_;
    const uint64_t t = now();
    return t <= moved_ns_ ? position_
                          : position_ + (t - moved_ns_) * cfg_.sample_rate / 1'000'000'000ull;
}

bool FakeEngine::alive() const { return !dead_ && now() < death_ns_; }

bool FakeEngine::connect(std::string& error) {
    // The engine's half: the Hello goes out through the codec.
    std::string bytes;
    wire::encode(hello_, bytes);

    // The client's half: versions first, so a mismatch is named even if
    // the rest of a newer Hello no longer parses.
    uint32_t protocol = 0, layout = 0;
    if (!wire::decode_hello_versions(bytes, protocol, layout, error)) return false;
    error = wire::version_mismatch(protocol, layout);
    if (!error.empty()) return false;
    Hello decoded;
    if (!wire::decode(bytes, decoded, error)) return false;
    hello_ = std::move(decoded);

    if (!writer_.init(block_.data(), block_.bytes(), cfg_.tracks, cfg_.tracks,
                      cfg_.publish_period_ns)) {
        error = "the fake engine could not lay out its state block";
        return false;
    }
    start_ns_ = now();
    last_publish_ns_ = start_ns_;
    publish();
    if (!view_.attach(block_.data(), block_.bytes(), error)) return false;
    connected_ = true;

    // A replica starts from the whole document, as after M7.
    model::ReplicationUpdate snap;
    std::string why;
    if (document_->snapshot(snap, why, wire::kMaxModelBytes)) broadcast(snap);
    apply_mix();
    send_catalog();
    offer_recovered();
    if (!folder_.empty()) announce_folder();
    announce_latency();
    post_event(ltc_sync_event(ltc_));
    replay_missing();
    if (!bounce_event_.empty()) queue(outbound_, bounce_event_);
    if (!consolidate_event_.empty()) queue(outbound_, consolidate_event_);
    if (!render_event_.empty()) queue(outbound_, render_event_);
    replay_editors();
    return true;
}

const model::Snapshot& FakeEngine::document() const { return document_->current(); }

float FakeEngine::live_level(model::Id id) const {
    const auto it = rides_.find(id);
    return it == rides_.end() ? -1.0f : it->second;
}

std::string FakeEngine::take_folder(int32_t take) const {
    const auto it = take_folders_.find(take);
    return it == take_folders_.end() ? std::string() : it->second;
}

void FakeEngine::announce_folder() {
    EngineEvent e;
    e.kind = EventKind::SessionFolder;
    e.text = folder_;
    e.flags = folder_untitled_ ? kFolderUntitled : 0u;
    post_event(e);
}

bool FakeEngine::name_folder(const std::string& file, std::string& why) {
    namespace fs = std::filesystem;
    if (!folder_untitled_ || folder_.empty()) return true;
    const fs::path target = fs::path(file).parent_path().lexically_normal();
    std::error_code ec;
    if (fs::exists(target, ec)) return true;
    // The engine's ActiveFolder::names_on_save(): a folder inside the
    // active one, itself included, is written to, not renamed to.
    const fs::path active = fs::path(folder_).lexically_normal();
    const auto mismatch = std::mismatch(active.begin(), active.end(), target.begin(), target.end());
    if (mismatch.first == active.end() ||
        (mismatch.first->empty() && std::next(mismatch.first) == active.end())) {
        return true;
    }
    for (fs::directory_iterator it(folder_, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() == ".sonora") return true;
    }
    // The engine's words: ActiveFolder::rename().
    if (mode_ == TransportState::Recording) {
        why = "stop recording to name the session; the take is being written to " +
              fs::path(folder_).filename().string() + " (take " + std::to_string(take_) + " is open)";
        return false;
    }
    if (fs::exists(folder_, ec)) {
        fs::rename(folder_, target, ec);
        if (ec) {
            why = "cannot rename " + folder_ + " to " + target.string() + ": " + ec.message();
            return false;
        }
    }
    for (auto& [take, folder] : take_folders_) {
        if (folder == folder_) folder = target.generic_string();
    }
    folder_ = target.generic_string();
    folder_untitled_ = false;
    announce_folder();
    return true;
}

bool FakeEngine::load(const std::string& op, std::string& why) {
    namespace fs = std::filesystem;
    std::string file;
    std::string_view bytes;
    if (!wire::decode_load(op, file, bytes, why)) return false;
    if (!load_refused_.empty()) {
        why = load_refused_;
        return false;
    }
    // The engine's words: Session::folder_change_refusal() after the prefix.
    if (mode_ == TransportState::Recording) {
        why = "stop recording before opening another session: take " + std::to_string(take_) +
              " is open";
        return false;
    }
    std::string folder;
    bool untitled = false;
    // A template (protocol 54): the session goes to a fresh Untitled folder
    // with the template's plugin states; the template's folder is only read.
    const std::string_view prefix = kLoadTemplatePrefix;
    if (file.compare(0, prefix.size(), prefix) == 0) {
        const fs::path t(file.substr(prefix.size()));
        std::error_code ec;
        if (cfg_.sessions_root.empty()) {
            why = "this engine has no sessions folder to make a session from a template in";
            return false;
        }
        if (!t.is_absolute() || t.extension() != ".sonora" || !fs::is_regular_file(t, ec)) {
            why = "there is no template session file at " + t.string();
            return false;
        }
        fs::path made;
        for (int n = 1; n < 10000; ++n) {
            made = fs::path(cfg_.sessions_root) / ("Untitled " + std::to_string(n));
            if (!fs::exists(made, ec)) break;
        }
        fs::create_directories(made / "Audio Files", ec);
        if (ec) {
            why = "the new session's folder could not be made: " + ec.message();
            return false;
        }
        for (const char* sub : {"Plugin State", "Plugin Files"}) {
            const fs::path base = t.parent_path() / sub;
            if (!fs::is_directory(fs::symlink_status(base, ec))) continue;
            for (fs::recursive_directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code type;
                if (!fs::is_regular_file(it->symlink_status(type))) continue;
                const fs::path to = made / it->path().lexically_relative(t.parent_path());
                fs::create_directories(to.parent_path(), type);
                fs::copy_file(it->path(), to, fs::copy_options::skip_existing, type);
            }
        }
        folder = made.lexically_normal().generic_string();
        untitled = true;
        file.clear();
    }
    if (!file.empty()) {
        const fs::path p(file);
        std::error_code ec;
        if (!p.is_absolute()) {
            why = "a session is opened by its file's absolute path, not \"" + file + "\"";
            return false;
        }
        if (fs::is_directory(p, ec)) {
            // An unsaved recording, as engine/control opens one.
            for (fs::directory_iterator it(p, ec), end; !ec && it != end; it.increment(ec)) {
                if (it->path().extension() == ".sonora") {
                    why = file + " holds a session file; open " + it->path().string() + " instead";
                    return false;
                }
            }
            // The engine's words: only a session folder, which its first
            // Save would rename.
            const auto spelled = [](const fs::path& d) {
                std::error_code e;
                fs::path c = fs::weakly_canonical(d, e);
                if (e) return fs::path();
                return c.filename().empty() ? c.parent_path() : c;
            };
            const bool of_root = !cfg_.sessions_root.empty() &&
                                 !spelled(p).empty() &&
                                 spelled(p).parent_path() == spelled(cfg_.sessions_root);
            if (!fs::is_directory(p / "Audio Files", ec) && !of_root) {
                why = file + " is not a session folder: it has no \"Audio Files\" folder";
                return false;
            }
            folder = p.lexically_normal().generic_string();
            untitled = true;
        } else if (!fs::is_regular_file(p, ec)) {
            why = "there is no session file at " + file;
            return false;
        } else {
            // common/session_files' session_folder_of(), which this module
            // may not link: a file in "Session File Backups/" is of the
            // folder above.
            fs::path dir = p.parent_path();
            if (dir.filename() == "Session File Backups") dir = dir.parent_path();
            folder = dir.lexically_normal().generic_string();
        }
    }
    // As engine/control: refused, the old session kept, when the new one's
    // Snapshot could not be sent.
    if (!document_->load(bytes, cfg_.sample_rate, why, load_parts_.get(), wire::kMaxModelBytes)) {
        return false;
    }
    // Per-session, as the engine's: the next session opens not ready and
    // at normal speed (ADR-0190: the ratio is not saved).
    record_ready_ = false;
    transport_flags_ &= ~uint32_t{kTransportMonitorMute | kTransportMonitorMono |
                                  kTransportLowLatency};
    varispeed_ = 1.0;
    if (!folder.empty()) {
        folder_ = folder;
        folder_untitled_ = untitled;
        // A take is numbered from what the folder holds; the fake's hold none.
        take_ = 1;
        announce_folder();
    }
    return true;
}

std::string FakeEngine::structure_refusal(const model::Snapshot& at,
                                          const model::MemberRef& member) const {
    std::vector<model::Id> after;
    if (!model::track_order_after(at, member, after)) return {};
    if (after.size() > at.edit->tracks.size() && after.size() > cfg_.tracks) {
        return "the engine was started with " + std::to_string(cfg_.tracks) +
               " tracks and the session has them all; delete a track before adding another";
    }
    if (std::string locked = structure_lock(); !locked.empty()) return locked;
    if (mode_ != TransportState::Recording) return {};
    return model::pinned_track_refusal(*at.edit, after, armed_, "is recording", "stop recording");
}

std::string FakeEngine::playlist_refusal(const model::EditState& now,
                                         const std::vector<model::Id>& changed) const {
    if (changed.empty()) return {};
    if (record_requested_) return model::take_starting_playlist_refusal();
    if (closing_take_ != 0) return model::take_closing_playlist_refusal(closing_take_);
    if (mode_ != TransportState::Recording) return {};
    return model::pinned_playlist_refusal(now, changed, armed_);
}

std::string FakeEngine::structure_lock() const {
    if (record_requested_) return model::take_starting_track_refusal();
    if (closing_take_ != 0) return model::take_closing_track_refusal(closing_take_);
    return {};
}

void FakeEngine::hold_record_start(bool hold) {
    hold_record_ = hold;
    if (hold || !record_requested_) return;
    record_requested_ = false;
    position_ = playhead();
    moved_ns_ = now();
    mode_ = TransportState::Recording;
    take_folders_[take_] = folder_;
    loop_preview_meets_take();
}

std::string FakeEngine::step_refusal(bool undo) const {
    const model::History& h = document_->history();
    if (undo ? !h.can_undo() : !h.can_redo()) return {};
    const auto& target = h.step_edit(undo ? h.undo_depth() - 1 : h.undo_depth() + 1);
    const model::EditState& now = *document_->current().edit;
    if (std::string refused = playlist_refusal(now, model::active_playlist_changes(now, *target));
        !refused.empty()) {
        return refused;
    }
    const std::vector<model::Id> after = model::track_order(*target);
    if (after == model::track_order(now)) return {};
    if (std::string locked = structure_lock(); !locked.empty()) return locked;
    if (mode_ != TransportState::Recording) return {};
    return model::pinned_track_refusal(now, after, armed_, "is recording", "stop recording");
}

void FakeEngine::carry_arms(const std::vector<model::Id>& before,
                            const std::vector<model::Id>& after) {
    if (before == after || mode_ == TransportState::Recording) return;
    std::vector<model::Id> armed;
    for (std::size_t i = 0; i < armed_.size() && i < before.size(); ++i) {
        if (armed_[i]) armed.push_back(before[i]);
    }
    for (std::size_t i = 0; i < armed_.size(); ++i) {
        armed_[i] = i < after.size() && std::find(armed.begin(), armed.end(), after[i]) != armed.end();
    }
}

void FakeEngine::apply_mix() {
    const model::Snapshot& doc = document_->current();
    rides_.clear();
    const auto& tracks = doc.edit->tracks;
    // A track past the document's end keeps its fader and mute, as the real
    // engine's does: its old plan plays it until the swap.
    for (std::size_t i = 0; i < gain_.size() && i < tracks.size(); ++i) {
        const model::TrackMix* m = doc.mix.find(tracks[i]->id);
        if (m == nullptr) continue;
        float db = m->gain_db;
        if (!(db >= model::kMinGainDb)) db = model::kMinGainDb;
        db = std::min(db, model::kMaxGainDb);
        gain_[i] = std::pow(10.0f, db / 20.0f);
        muted_[i] = m->mute;
        input_monitor_[i] =
            m->monitor == model::MonitorMode::Input && tracks[i]->kind == model::TrackKind::Audio;
    }
    uint32_t silent = 0;
    for (std::size_t i = 0; i < silent_.size(); ++i) {
        silent_[i] = i < tracks.size() && tracks[i]->kind != model::TrackKind::Audio;
        if (!silent_[i]) continue;
        ++silent;
    }
    // As the engine: an arm left on a MIDI or record-safe track goes, but
    // not during a take.
    if (mode_ != TransportState::Recording) disarm_unarmable();
    // The real engine's notice, said when the count changes
    // (EngineControlServer::show_document).
    if (silent != silent_said_) {
        silent_said_ = silent;
        if (silent > 0) {
            EngineEvent e;
            e.kind = EventKind::Notice;
            e.text = "playback: " + std::to_string(silent) +
                     (silent == 1 ? " MIDI or instrument track plays"
                                  : " MIDI or instrument tracks play") +
                     " nothing yet; this version edits and saves MIDI but does not play it";
            post_event(e);
        }
    }
}

void FakeEngine::send_catalog() {
    PluginCatalog c;
    c.generation = catalog_generation_;
    c.plugins = cfg_.plugins;
    std::string bytes, error;
    if (wire::encode(c, bytes, error)) queue(outbound_, bytes);
}

void FakeEngine::script_catalog(std::vector<PluginInfo> plugins) {
    cfg_.plugins = std::move(plugins);
    ++catalog_generation_;
    if (!connected_) return;
    send_catalog();
    refresh_faults(false);
}

bool FakeEngine::script_plugin_telemetry(uint64_t insert, PluginTelemetry frame) {
    if (!connected_ || find_insert(document_->current(), insert) == nullptr) return false;
    frame.insert = insert;
    if (!telemetry_throttle_.admit(insert, frame.sequence, now())) return false;
    std::string bytes, error;
    if (!wire::encode(frame, bytes, error)) return false;
    queue(outbound_, bytes);
    return true;
}

void FakeEngine::script_plugin_latency(const std::string& plugin_id, uint32_t frames) {
    plugin_latency_[plugin_id] = frames;
}

void FakeEngine::script_insert_fault(uint64_t insert, const std::string& why) {
    if (why.empty()) {
        faults_.erase(insert);
    } else {
        faults_[insert] = why;
        ++misses_[insert];
    }
    if (connected_) refresh_faults(false);
}

void FakeEngine::script_editor_change(uint64_t insert, const std::string& key, float value) {
    editor_moved_[insert][key] = value;
    plugin_values_[insert][key] = value;
}

void FakeEngine::script_editor_gesture_end(uint64_t insert) { record_editor_values(insert); }

void FakeEngine::script_editor_closed(uint64_t insert) { record_editor_values(insert); }

void FakeEngine::script_plugin_state(uint64_t insert, const std::string& sha256, uint64_t bytes) {
    plugin_state_[insert] = ScriptedState{sha256, bytes};
}

float FakeEngine::plugin_value(uint64_t insert, const std::string& key) const {
    const auto it = plugin_values_.find(insert);
    if (it == plugin_values_.end()) return std::numeric_limits<float>::quiet_NaN();
    const auto v = it->second.find(key);
    return v == it->second.end() ? std::numeric_limits<float>::quiet_NaN() : v->second;
}

bool FakeEngine::apply_own(const std::string& op, std::string& why) {
    model::ReplicationUpdate u;
    if (!document_->apply(op, u, why)) return false;
    broadcast(to_wire(u));
    return true;
}

void FakeEngine::record_editor_values(uint64_t insert) {
    const auto moved = editor_moved_.find(insert);
    if (moved == editor_moved_.end()) return;
    const model::InsertMix* m = document_->current().mix.find_insert(insert);
    model::SetInsertParams op;
    op.insert = insert;
    if (m != nullptr) op.params = m->params;
    for (const auto& [key, value] : moved->second) {
        bool found = false;
        for (model::ParamValue& p : op.params) {
            if (p.key != key) continue;
            p.value = value;
            found = true;
        }
        if (!found) op.params.push_back(model::ParamValue{key, value});
    }
    editor_moved_.erase(moved);
    std::string bytes, why;
    if (model::encode_operation(op, bytes, why)) apply_own(bytes, why);
}

namespace {

// Through a temporary file and a rename, as the engine writes, unsynced.
bool write_replacing(const std::filesystem::path& target, const std::string& bytes) {
    const std::filesystem::path tmp = target.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!out) return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, target, ec);
    if (ec) std::filesystem::remove(tmp, ec);
    return !ec;
}

}  // namespace

bool FakeEngine::save(const std::string& op, std::string& why) {
    namespace fs = std::filesystem;
    std::string file, bytes;
    if (!wire::decode_save(op, file, bytes, why)) return false;
    if (!save_failure_.empty()) {
        why = save_failure_;
        return false;
    }
    const fs::path path(file);
    if (!path.is_absolute() || path.extension() != ".sonora") {
        why = "a session file is an absolute path ending in \".sonora\", not \"" + file + "\"";
        return false;
    }
    if (!name_folder(file, why)) return false;
    if (!write_session(file, bytes, why)) return false;
    ++saves_;
    return true;
}

bool FakeEngine::save_as(const std::string& op, std::string& why) {
    namespace fs = std::filesystem;
    std::string file, bytes;
    uint32_t flags = 0;
    if (!wire::decode_save_as(op, file, flags, bytes, why)) return false;
    const bool copy = (flags & kSaveAsCopy) != 0;
    const bool media = (flags & kSaveAsNoAudio) == 0;
    if (!media && !copy) {
        why = "a session saved as without its audio would point outside its folder; Save Copy In "
              "can leave the audio out";
        return false;
    }
    if (mode_ == TransportState::Recording) {
        why = "stop recording before saving the session as another: a take is open";
        return false;
    }
    if (!save_failure_.empty()) {
        why = save_failure_;
        return false;
    }
    const fs::path path(file);
    if (!path.is_absolute() || path.extension() != ".sonora") {
        why = "a session file is an absolute path ending in \".sonora\", not \"" + file + "\"";
        return false;
    }
    const fs::path target = path.parent_path().lexically_normal();
    const auto within = [](const fs::path& inner, const fs::path& outer) {
        const auto m = std::mismatch(outer.begin(), outer.end(), inner.begin(), inner.end());
        return m.first == outer.end() || (m.first->empty() && std::next(m.first) == outer.end());
    };
    const fs::path active = fs::path(folder_).lexically_normal();
    if (!folder_.empty() && (within(target, active) || within(active, target))) {
        why = "a session cannot be saved as into its own folder or around it (" + target.string() +
              "); use Save";
        return false;
    }
    std::error_code ec;
    if (fs::exists(fs::symlink_status(target, ec)) &&
        (!fs::is_directory(fs::symlink_status(target, ec)) || !fs::is_empty(target, ec))) {
        why = target.string() + " exists and is not empty; choose another name";
        return false;
    }
    const bool made = !fs::exists(target, ec);
    fs::create_directories(target, ec);
    const auto fail = [&](std::string reason) {
        std::error_code rm;
        if (made) fs::remove_all(target, rm);
        why = std::move(reason);
        return false;
    };
    if (media && !folder_.empty()) {
        for (const char* sub : {"Audio Files", "MIDI Files"}) {
            const fs::path base = active / sub;
            if (!fs::is_directory(fs::symlink_status(base, ec))) continue;
            for (fs::recursive_directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code type;
                if (!fs::is_regular_file(it->symlink_status(type))) continue;
                const fs::path to = target / it->path().lexically_relative(active);
                fs::create_directories(to.parent_path(), type);
                fs::create_hard_link(it->path(), to, type);
                if (type) fs::copy_file(it->path(), to, type);
                if (type) return fail("copying " + it->path().string() + " failed: " + type.message());
            }
        }
    }
    if (!write_session(file, bytes, why)) return fail(why);
    if (!copy) {
        folder_ = target.generic_string();
        folder_untitled_ = false;
        announce_folder();
    }
    ++saves_;
    return true;
}

bool FakeEngine::write_session(const std::string& file, const std::string& bytes, std::string& why) {
    namespace fs = std::filesystem;
    const fs::path path(file);
    std::set<std::string> refs;
    std::string parse_why;
    if (!model::sequence_references(bytes, refs, parse_why)) {
        why = "what was to be saved is not a session file: " + parse_why;
        return false;
    }
    model::SequenceDigests digests;
    std::vector<model::NamedSequence> named = model::named_sequences(document_->current(), digests);
    for (const std::string& sha : refs) {
        const bool held = std::any_of(named.begin(), named.end(), [&](const model::NamedSequence& n) {
            return n.ref.sha256 == sha;
        });
        if (!held) {
            why = "the session names MIDI data the engine does not hold (" + sha.substr(0, 12) +
                  "...), perhaps from an edit it refused; save again";
            return false;
        }
    }
    std::error_code ec;
    const fs::path dir = path.parent_path() / "MIDI Sequences";
    fs::create_directories(path.parent_path(), ec);
    for (model::NamedSequence& n : named) {
        if (n.data->missing || refs.count(n.ref.sha256) == 0) continue;
        const fs::path target = dir / (n.ref.sha256 + ".msq");
        if (fs::exists(target, ec)) continue;
        fs::create_directories(dir, ec);
        if (n.encoded.empty()) n.encoded = model::encode_sequence(*n.data);
        if (!write_replacing(target, n.encoded)) {
            why = "writing " + target.string() + " failed";
            return false;
        }
    }
    if (!write_replacing(path, bytes)) {
        why = "saving " + file + " failed";
        return false;
    }
    return true;
}

// ADR-0012 §8: values moved in an editor first, then the state, each as
// the operation a replica applies; the caller replies after them.
bool FakeEngine::flush_plugin_state(const std::string& which, std::string& why) {
    std::vector<model::Id> targets;
    const model::Snapshot& s = document_->current();
    if (which.empty()) {
        for (const auto& t : s.edit->tracks) {
            for (const model::Insert& in : t->inserts) targets.push_back(in.id);
        }
    } else {
        model::Id id = 0;
        for (const char ch : which) {
            if (ch < '0' || ch > '9' || id > (UINT64_MAX - 9) / 10) {
                why = "\"" + which + "\" is not an insert id";
                return false;
            }
            id = id * 10 + static_cast<model::Id>(ch - '0');
        }
        if (find_insert(s, id) == nullptr) {
            why = "insert " + which + " is not on any track";
            return false;
        }
        targets.push_back(id);
    }
    std::string down;
    for (const model::Id id : targets) {
        record_editor_values(id);
        const auto st = plugin_state_.find(id);
        if (st == plugin_state_.end()) continue;
        const model::Snapshot& now = document_->current();
        const model::TrackEdit* track = nullptr;
        const model::Insert* in = find_insert(now, id, &track);
        if (in == nullptr) continue;
        if (faults_.count(id) != 0) {
            down += (down.empty() ? "" : "; ") + in->plugin.name + " (" + track->name +
                    ", slot " + slot_name(in->slot) + "): its host is down";
            continue;
        }
        const model::InsertMix* m = now.mix.find_insert(id);
        const model::StateRef ref{model::plugin_state_file(st->second.sha256), st->second.sha256,
                                  st->second.bytes};
        if (m != nullptr && m->state == ref) continue;
        std::string bytes;
        if (!model::encode_operation(model::SetInsertState{id, ref}, bytes, why) ||
            !apply_own(bytes, why)) {
            return false;
        }
    }
    if (!down.empty()) {
        why = "no state from " + down;
        return false;
    }
    return true;
}

// ADR-0012 §6.1 and §8: an active insert whose plugin is not here, or whose
// host is down, has one fault standing; nothing else does.
void FakeEngine::refresh_faults(bool reset) {
    const auto say = [&](uint64_t insert, const std::string& text) {
        EngineEvent e;
        e.kind = EventKind::PluginFault;
        e.insert = insert;
        e.text = text;
        post_event(e);
    };
    if (reset) {
        for (const auto& [insert, text] : said_faults_) say(insert, "");
        said_faults_.clear();
    }
    std::map<uint64_t, std::string> now;
    const model::Snapshot& s = document_->current();
    for (const auto& t : s.edit->tracks) {
        for (const model::Insert& in : t->inserts) {
            if (!in.active) continue;
            const std::string where =
                in.plugin.name + " (" + t->name + ", slot " + slot_name(in.slot) + ")";
            if (find_plugin(cfg_.plugins, in.plugin.format, in.plugin.id) == nullptr) {
                now[in.id] = where + " is not installed here (" + in.plugin.id +
                             "); the insert is kept, out of the chain";
            } else if (const auto f = faults_.find(in.id); f != faults_.end()) {
                now[in.id] = where + ": " + f->second;
            }
        }
    }
    // A host is gone with its insert: a scripted fault does not outlive it.
    for (auto it = faults_.begin(); it != faults_.end();) {
        it = find_insert(s, it->first) == nullptr ? faults_.erase(it) : std::next(it);
    }
    for (auto it = said_faults_.begin(); it != said_faults_.end();) {
        if (now.count(it->first) != 0) {
            ++it;
            continue;
        }
        say(it->first, "");
        it = said_faults_.erase(it);
    }
    for (const auto& [insert, text] : now) {
        const auto was = said_faults_.find(insert);
        if (was != said_faults_.end() && was->second == text) continue;
        said_faults_[insert] = text;
        say(insert, text);
    }
}

bool FakeEngine::plugin_change(const PluginParameterChange& c, std::string& why) {
    const model::Insert* in = find_insert(document_->current(), c.insert);
    if (in == nullptr) {
        why = "insert " + std::to_string(c.insert) + " is not on any track";
        return false;
    }
    const PluginInfo* p = find_plugin(cfg_.plugins, in->plugin.format, in->plugin.id);
    if (p == nullptr) {
        why = in->plugin.name + " is not installed here";
        return false;
    }
    const PluginParam* q = nullptr;
    for (const PluginParam& each : p->params) {
        if (each.key == c.key) q = &each;
    }
    if (q == nullptr) {
        why = p->name + " has no parameter \"" + c.key + "\"";
        return false;
    }
    // Written so that NaN fails it.
    if (!(c.value >= q->min && c.value <= q->max)) {
        why = q->name + " must be from " + number(q->min) + " to " + number(q->max);
        return false;
    }
    plugin_values_[c.insert][c.key] = c.value;
    return true;
}

// One host per chain (ADR-0012 §2): a faulted insert takes its whole chain
// down, and a chain that runs adds one IPC block to its inserts' latency.
void FakeEngine::insert_fields(TrackFields* tracks, uint32_t count, TransportFields& tf) const {
    const model::Snapshot& s = document_->current();
    uint32_t worst = 0;
    for (uint32_t t = 0; t < count && t < s.edit->tracks.size(); ++t) {
        const model::TrackEdit& tr = *s.edit->tracks[t];
        // ADR-0367: its chain's width as the engine walks it.
        std::vector<const model::Insert*> active;
        for (const model::Insert& in : tr.inserts)
            if (in.active) active.push_back(&in);
        std::sort(active.begin(), active.end(),
                  [](const model::Insert* a, const model::Insert* b) { return a->slot < b->slot; });
        std::vector<InsertShape> shapes;
        for (const model::Insert* in : active) shapes.push_back(shape_of(cfg_.plugins, in->plugin));
        if (tr.channels == 1 && chain_width(1, shapes).out_channels == 2) tracks[t].flags |= kTrackStereoOut;
        bool down = false;
        for (const model::Insert& in : tr.inserts) {
            down = down || (in.active && faults_.count(in.id) != 0);
        }
        uint32_t chain = 0;
        bool running = false;
        for (const model::Insert& in : tr.inserts) {
            InsertFields& f = tracks[t].inserts[in.slot];
            const model::InsertMix* m = s.mix.find_insert(in.id);
            f.flags = kInsertPresent | (in.active ? kInsertActive : 0u) |
                      (m != nullptr && m->bypass ? kInsertBypassed : 0u);
            const auto miss = misses_.find(in.id);
            f.misses = miss != misses_.end() ? miss->second : 0;
            const auto unmapped = touches_unmapped_.find(in.id);
            f.touches_unmapped = unmapped != touches_unmapped_.end() ? unmapped->second : 0;
            if (find_plugin(cfg_.plugins, in.plugin.format, in.plugin.id) == nullptr) {
                f.flags |= kInsertMissing;
            } else if (faults_.count(in.id) != 0) {
                f.flags |= kInsertFaulted;
            } else if (in.active && !down) {
                f.flags |= kInsertRunning;
                const auto lat = plugin_latency_.find(in.plugin.id);
                f.latency_frames = lat != plugin_latency_.end() ? lat->second : 0;
                chain += f.latency_frames;
                running = true;
            }
        }
        tracks[t].latency_frames = running ? chain + cfg_.buffer_frames : 0;
        const auto lost = touches_lost_.find(t);
        tracks[t].touches_lost = lost != touches_lost_.end() ? lost->second : 0;
        worst = std::max(worst, tracks[t].latency_frames);
    }
    tf.compensation_frames = worst;
}

void FakeEngine::queue(std::deque<std::string>& q, const std::string& message) {
    std::vector<std::string> frames;
    std::string error;
    if (!wire::split_frames(message, frames, error)) return;
    for (std::string& f : frames) q.push_back(std::move(f));
}

void FakeEngine::script_inputs(bool connected, const std::string& why) {
    if (connected == inputs_connected_) return;
    inputs_connected_ = connected;
    health_ = connected ? (health_ & ~kHealthNoInputs) : (health_ | kHealthNoInputs);
    EngineEvent e;
    e.kind = EventKind::InputsMissing;
    e.text = connected ? std::string() : (why.empty() ? "no capture input is connected" : why);
    post_event(e);
}

std::string FakeEngine::take_file(int32_t take) {
    return "Audio 1_" + std::string(take < 10 ? "0" : "") + std::to_string(take) + ".wav";
}

// The engine control thread's check, in the same words.
void FakeEngine::disarm_unarmable() {
    std::string ignored;
    for (std::size_t i = 0; i < armed_.size(); ++i) {
        if (armed_[i] && !model::may_record_arm(document_->current(), i, ignored)) {
            armed_[i] = false;
        }
    }
}

void FakeEngine::follow_take_end() {
    const bool recording = mode_ == TransportState::Recording;
    if (was_recording_ && !recording) disarm_unarmable();
    was_recording_ = recording;
}

void FakeEngine::check_take() {
    if (mode_ != TransportState::Recording) return;
    if (fail_takes_ && failed_take_ != take_) {
        failed_take_ = take_;
        take_failed_shown_ = true;
        health_ |= kHealthTakeFailed;
        EngineEvent e;
        e.kind = EventKind::TakeFailed;
        e.frame = static_cast<uint64_t>(take_);
        e.text = "take " + std::to_string(take_) + " failed: " + take_file(take_) +
                 ": no space left on device. Nothing more is being written; stop the take";
        post_event(e);
    } else if (!fail_takes_ && take_ != failed_take_ && take_failed_shown_) {
        take_failed_shown_ = false;
        health_ &= ~kHealthTakeFailed;
        EngineEvent e;
        e.kind = EventKind::TakeFailed;
        e.frame = static_cast<uint64_t>(take_);
        post_event(e);
    }
}

uint64_t FakeEngine::send(const CommandRequest& request) {
    CommandRequest r = request;
    r.seq = ++seq_;
    std::string bytes;
    wire::encode(r, bytes);
    queue(inbound_, bytes);
    return r.seq;
}

uint64_t FakeEngine::send(const ParameterChange& change) {
    ParameterChange c = change;
    c.seq = ++seq_;
    std::string bytes;
    wire::encode(c, bytes);
    queue(inbound_, bytes);
    return c.seq;
}

uint64_t FakeEngine::send(const PluginParameterChange& change) {
    PluginParameterChange c = change;
    c.seq = ++seq_;
    std::string bytes;
    wire::encode(c, bytes);
    queue(inbound_, bytes);
    return c.seq;
}

uint64_t FakeEngine::submit(const ModelRequest& request) {
    ModelRequest m = request;
    m.seq = ++seq_;
    std::string bytes;
    wire::encode(m, bytes);
    queue(inbound_, bytes);
    return m.seq;
}

namespace {

// The track index of `id` in display order; -1 if gone or not audio.
int audio_track_of(const model::Snapshot& doc, uint64_t id) {
    const auto& tracks = doc.edit->tracks;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (tracks[i]->id == id && tracks[i]->kind == model::TrackKind::Audio) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::string fake_seconds(uint64_t frames, uint32_t rate) {
    char text[32];
    std::snprintf(text, sizeof text, "%.3f s", rate ? static_cast<double>(frames) / rate : 0.0);
    return text;
}

}  // namespace

void FakeEngine::offer_recovered() {
    const model::Snapshot& doc = document_->current();
    std::set<std::string> named;
    for (const model::Source& s : doc.sources->sources) named.insert(s.path);
    named.insert(doc.settings.left_takes.begin(), doc.settings.left_takes.end());
    offered_.clear();
    std::string text;
    for (const RecoveredTake& r : recovered_) {
        if (r.folder != folder_ || named.count(r.path) != 0 || r.frames == 0) continue;
        offered_.push_back(r);
        const std::string name = r.path.substr(r.path.rfind('/') + 1);
        if (!text.empty()) text += "\n";
        text += name + ": take " + std::to_string(r.take);
        const int t = audio_track_of(doc, r.track_id);
        if (t < 0) {
            text += ", " + fake_seconds(r.frames, cfg_.sample_rate) +
                    ", into the audio pool only: its track is not in this session";
        } else {
            text += " on \"" + doc.edit->tracks[static_cast<std::size_t>(t)]->name + "\" at " +
                    fake_seconds(r.position, cfg_.sample_rate) + ", " +
                    fake_seconds(r.frames, cfg_.sample_rate) + " long";
        }
    }
    if (offered_.empty()) return withdraw_recovered();
    EngineEvent e;
    e.kind = EventKind::RecoveryOffer;
    e.frame = offered_.size();
    e.text = text;
    offer_standing_ = true;
    post_event(e);
}

void FakeEngine::withdraw_recovered() {
    offered_.clear();
    if (!offer_standing_) return;
    offer_standing_ = false;
    EngineEvent e;
    e.kind = EventKind::RecoveryOffer;
    post_event(e);
}

bool FakeEngine::place_recovered(std::string& why) {
    if (offered_.empty()) {
        why = "no recovered takes are waiting to be placed";
        return false;
    }
    if (mode_ == TransportState::Recording) {
        why = "recovered takes are placed while stopped; stop the take first";
        return false;
    }
    // One step per take, as the engine's add_closed_take() makes them.
    std::map<int32_t, model::Compound> steps;
    std::vector<model::Member> pool;
    model::Id next = document_->current().next_id;
    for (const RecoveredTake& r : offered_) {
        const model::Snapshot& doc = document_->current();
        model::AddSource a;
        a.source.id = next++;
        a.source.path = r.path;
        a.source.channels = r.channels;
        a.source.length = static_cast<model::Frames>(r.frames);
        a.source.time_reference = static_cast<int64_t>(r.position);
        a.source.kind = model::SourceKind::Recorded;
        a.source.take = r.take;
        const int t = audio_track_of(doc, r.track_id);
        if (t < 0 || r.channels < doc.edit->tracks[static_cast<std::size_t>(t)]->channels) {
            pool.push_back(a);
            continue;
        }
        const model::TrackEdit& track = *doc.edit->tracks[static_cast<std::size_t>(t)];
        a.source.recorded_on_track = track.id;
        model::RecordTake rec;
        rec.track = track.id;
        rec.playlist = track.active_playlist;
        rec.region.id = next++;
        const std::string name = r.path.substr(r.path.rfind('/') + 1);
        rec.region.name = name.substr(0, name.rfind('.'));
        rec.region.position = static_cast<model::Frames>(r.position);
        rec.region.length = static_cast<model::Frames>(r.frames);
        for (uint16_t c = 0; c < track.channels; ++c) {
            rec.region.channels.push_back({a.source.id, c});
        }
        rec.split_right_id = next++;
        model::Compound& step = steps[r.take];
        step.label = "Place Recovered Takes";
        step.ops.push_back(a);
        step.ops.push_back(rec);
    }
    if (!pool.empty()) {
        model::Compound c;
        c.label = "Place Recovered Takes";
        c.ops = std::move(pool);
        steps[INT32_MAX] = std::move(c);
    }
    for (auto& [take, step] : steps) {
        model::ReplicationUpdate u;
        std::string refused;
        if (document_->apply(model::Operation{std::move(step)}, u, refused)) {
            broadcast(u);
        } else {
            EngineEvent e;
            e.kind = EventKind::Notice;
            e.text = "recovered take " + std::to_string(take) + " could not be placed: " + refused;
            post_event(e);
        }
    }
    withdraw_recovered();
    return true;
}

void FakeEngine::post_event(const EngineEvent& event) {
    std::string bytes;
    wire::encode(event, bytes);
    queue(outbound_, bytes);
}

void FakeEngine::script_peak(uint32_t track, float peak) {
    if (track < scripted_.size()) scripted_[track] = peak;
}

void FakeEngine::reply(uint64_t seq, DispatchResult result, std::string message,
                       uint64_t restored_from_autosave_at) {
    CommandReply r;
    r.seq = seq;
    r.result = result;
    r.message = std::move(message);
    r.restored_from_autosave_at = restored_from_autosave_at;
    std::string bytes;
    wire::encode(r, bytes);
    queue(outbound_, bytes);
}

void FakeEngine::broadcast(const ModelUpdate& u) {
    std::string bytes;
    wire::encode(u, bytes);
    queue(outbound_, bytes);
}

void FakeEngine::broadcast(const model::ReplicationUpdate& u) {
    if (u.kind != model::ReplicationUpdate::Kind::Snapshot) {
        broadcast(to_wire(u));
        return;
    }
    // As engine/control sends it: header, parts, the window last.
    ModelUpdate header = to_wire(u);
    header.kind = ModelUpdateKind::SnapshotHeader;
    header.bytes.clear();
    header.part_count = u.parts.size();
    header.part_bytes = 0;
    for (const std::string& p : u.parts) header.part_bytes += p.size();
    if (!u.parts.empty()) broadcast(header);
    for (const std::string& p : u.parts) {
        ModelUpdate part;
        part.kind = ModelUpdateKind::SnapshotPart;
        part.revision = u.revision;
        part.undo_floor = u.undo_floor;
        part.bytes = p;
        broadcast(part);
    }
    broadcast(to_wire(u));
}

void FakeEngine::poll(Inbox& inbox) {
    if (!connected_ || !alive()) {
        // A dead engine's requests go nowhere, and nothing comes back.
        inbound_.clear();
        return;
    }
    std::string bytes, error;
    while (!inbound_.empty()) {
        const std::string frame = std::move(inbound_.front());
        inbound_.pop_front();
        if (engine_side_.add(frame, bytes, error) == wire::Reassembler::Result::Complete) {
            handle(bytes);
        }
    }
    follow_take_end();
    check_take();
    check_latency();
    check_bounce();
    check_consolidate();
    check_render();
    publish();

    // The client's half: everything back through the codec.
    while (!outbound_.empty()) {
        const std::string frame = std::move(outbound_.front());
        outbound_.pop_front();
        if (client_side_.add(frame, bytes, error) != wire::Reassembler::Result::Complete) {
            continue;
        }
        wire::decode_into(bytes, inbox, error);
    }
}

void FakeEngine::handle(const std::string& bytes) {
    wire::Type type{};
    std::string error;
    if (!wire::peek_type(bytes, type)) return;
    if (type == wire::Type::CommandRequest) {
        CommandRequest r;
        if (!wire::decode(bytes, r, error)) return;
        if (find_command(r.command) == nullptr) {
            reply(r.seq, DispatchResult::UnknownCommand, "");
            return;
        }
        if (!is_engine_command(r.command)) {
            reply(r.seq, DispatchResult::NotImplemented,
                  r.command + " is the interface's own command; the engine does not run it");
            return;
        }
        if (std::find(planned_.begin(), planned_.end(), r.command) != planned_.end()) {
            planned_log_.push_back({r.command, r.target});
            reply(r.seq, DispatchResult::Ok, "");
            return;
        }
        if (elastic_ && r.command == "audio.elastic") {
            std::string why;
            const bool ok = elastic(r, why);
            reply(r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? "" : why);
            return;
        }
        if (loop_preview_enabled_ &&
            (r.command == kCommandStartLoopPreview || r.command == kCommandStopLoopPreview)) {
            std::string why;
            const bool ok = loop_preview_command(r, why);
            reply(r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? "" : why);
            return;
        }
        if (stereo_combine_enabled_ &&
            (r.command == kCommandCombineStereo || r.command == kCommandSplitMono)) {
            const bool ok = cfg_.stereo_combine_refusal.empty() && !r.argument.empty();
            reply(r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed,
                  ok ? "" : cfg_.stereo_combine_refusal);
            return;
        }
        if (mix_assist_enabled_ &&
            (r.command == kCommandProposeMixPlan || r.command == kCommandMixFeatures ||
             r.command == kCommandApplyMixPlan || r.command == kCommandRegisterRefStyle ||
             (mix_ab_enabled_ && r.command == kCommandMixPlanAb))) {
            std::string text;
            const bool ok = mix_assist_command(r, text);
            reply(r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, std::move(text));
            return;
        }
        if (files_enabled_ &&
            (r.command == kCommandPluginFileSet || r.command == kCommandPluginFileGet)) {
            std::string text;
            const bool ok = files_command(r, text);
            reply(r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, std::move(text));
            return;
        }
        if (unused_media_enabled_ && is_unused_media_command(r.command)) {
            std::string text;
            const bool ok = unused_media_command(r, text);
            reply(r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, std::move(text));
            return;
        }
        if (about_enabled_ && r.command == kCommandAboutGet) {
            std::string text;
            const bool ok = about_command(r, text);
            reply(r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, std::move(text));
            return;
        }
        if (rate_switch_enabled_ && r.command == kCommandSwitchRate) {
            std::string why;
            const bool ok = rate_switch_command(r, why);
            reply(r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? "" : why);
            return;
        }
        const auto& ids = engine_commands();
        if (std::find(ids.begin(), ids.end(), r.command) == ids.end()) {
            reply(r.seq, DispatchResult::NotImplemented, "");
            return;
        }
        std::string why;
        const bool ok = command(r, why);
        follow_take_end();
        loop_preview_meets_take();
        reply(r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? "" : why);
    } else if (type == wire::Type::ParameterChange) {
        ParameterChange c;
        if (!wire::decode(bytes, c, error)) return;
        // As the real engine: by model id, refused by name, and never a
        // document change (ADR-0022 update of 2026-10-31).
        const bool aux = c.param == ParamId::AuxGain;
        if (aux || c.param == ParamId::SendLevel) {
            const model::EditState& edit = *document_->current().edit;
            bool found = false;
            const auto has = [&](const std::vector<model::Send>& sends) {
                for (const model::Send& sd : sends) found = found || sd.id == c.id;
            };
            const auto engine_tracks = std::min<std::size_t>(edit.tracks.size(), cfg_.tracks);
            for (std::size_t i = 0; !aux && i < engine_tracks; ++i) has(edit.tracks[i]->sends);
            for (std::size_t b = 0; b < edit.buses.size() && b < cfg_.max_buses; ++b) {
                if (aux) {
                    found = found || edit.buses[b].id == c.id;
                } else {
                    has(edit.buses[b].sends);
                }
            }
            if (!(c.value >= 0.0f && c.value <= 4.0f)) {
                reply(c.seq, DispatchResult::Failed,
                      aux ? "aux gain must be from 0 to 4 (linear)"
                          : "send level must be from 0 to 4 (linear)");
            } else if (!found) {
                reply(c.seq, DispatchResult::Failed,
                      (aux ? "there is no aux bus " : "there is no send ") + std::to_string(c.id));
            } else {
                rides_[c.id] = c.value;
                reply(c.seq, DispatchResult::Ok, "");
            }
            return;
        }
        if (c.track >= cfg_.tracks) {
            reply(c.seq, DispatchResult::Failed,
                  "there is no track " + std::to_string(c.track + 1));
        } else if (c.param == ParamId::Pan && !(c.value >= -1.0f && c.value <= 1.0f)) {
            reply(c.seq, DispatchResult::Failed, "pan must be from -1 to 1");
        } else if (c.param == ParamId::VolumeTrim) {
            reply(c.seq, DispatchResult::Failed, kVolumeTrimRefusal);
        } else if (c.param == ParamId::Gain && !(c.value >= 0.0f && c.value <= 4.0f)) {
            reply(c.seq, DispatchResult::Failed, "gain must be from 0 to 4 (linear)");
        } else {
            if (c.param == ParamId::Gain) gain_[c.track] = c.value;
            reply(c.seq, DispatchResult::Ok, "");
        }
    } else if (type == wire::Type::PluginParameterChange) {
        PluginParameterChange c;
        if (!wire::decode(bytes, c, error)) return;
        std::string why;
        const bool ok = plugin_change(c, why);
        reply(c.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? "" : why);
    } else if (type == wire::Type::ModelRequest) {
        ModelRequest m;
        if (!wire::decode(bytes, m, error)) return;
        model::ReplicationUpdate u;
        std::string why, snapshot_failed;
        bool ok = false;
        // The real engine's rule: faders are written from the document only
        // when an update changed what they hold, so an unrelated edit leaves
        // a ride where it is.
        // DiscardAutosave opens the saved file again: a Load in all but name.
        const bool opens =
            m.action == ModelAction::Load || m.action == ModelAction::DiscardAutosave;
        uint64_t restored_at = 0;
        bool mix_changed = m.action == ModelAction::Resync || opens;
        std::vector<model::Id> order_before;
        for (const auto& t : document_->current().edit->tracks) order_before.push_back(t->id);
        const model::MixState mix_before = document_->current().mix;
        switch (m.action) {
            case ModelAction::Apply: {
                model::Operation op;
                if (!model::decode_operation(m.op, op, why)) break;
                // Per member, on the state the members before it made, as
                // engine/control asks (ADR-0009 update 2026-10-14).
                const model::MemberCheck check = [&](const model::Snapshot& at,
                                                     model::MemberRef member) {
                    if (member.holds<model::AddBus>() &&
                        at.edit->buses.size() >= cfg_.max_buses) {
                        return "the engine was started with room for " +
                               std::to_string(cfg_.max_buses) +
                               " aux buses, and this session has them all (limit: max_buses)";
                    }
                    if (member.holds<model::SetMix>() || member.holds<model::SetMonitorBus>()) {
                        mix_changed = true;
                    }
                    const auto* set = member.get_if<model::SetSettings>();
                    if (set != nullptr && mode_ == TransportState::Recording) {
                        std::string refusal = take_punch_refusal(
                            at.settings.transport, set->settings.transport);
                        if (!refusal.empty()) return refusal;
                    }
                    if (std::string refusal = relink_refusal(member); !refusal.empty()) {
                        return refusal;
                    }
                    if (std::string refusal = structure_refusal(at, member); !refusal.empty()) {
                        return refusal;
                    }
                    if (std::string refusal =
                            playlist_refusal(*at.edit, model::active_playlist_changes(at, member));
                        !refusal.empty()) {
                        return refusal;
                    }
                    return insert_refusal(at, cfg_.plugins, member);
                };
                ok = document_->apply(op, u, why, check);
                if (ok) preset_steps_->applied(op, document_->current().revision);
                if (ok) note_relinks(op);
                break;
            }
            case ModelAction::Undo:
            case ModelAction::Redo: {
                const bool undo = m.action == ModelAction::Undo;
                why = step_refusal(undo);
                if (!why.empty()) break;
                // As engine/control's step_history(): the step, then a
                // preset's values.
                const std::optional<model::Operation> values =
                    preset_steps_->values(document_->history(), undo);
                ok = undo ? document_->undo(u, why) : document_->redo(u, why);
                if (ok && values) {
                    broadcast(u);
                    model::ReplicationUpdate restored;
                    ok = document_->apply(*values, restored, why);
                    u = std::move(restored);
                }
                break;
            }
            case ModelAction::Resync:
                ok = document_->snapshot(u, why, wire::kMaxModelBytes);
                break;
            case ModelAction::Load:
            case ModelAction::DiscardAutosave: {
                // Accepted, its Snapshot always encodes, and a failure there
                // is only the backstop's Notice.
                std::string plain;
                if (m.action == ModelAction::DiscardAutosave) {
                    ok = discard_autosave(why);
                } else {
                    ok = restore_op(m.op, plain, restored_at, why) && load(plain, why);
                }
                if (ok) {
                    note_opened();
                    preset_steps_->reset();
                }
                if (!ok) restored_at = 0;
                load_parts_.reset();
                load_refused_.clear();
                if (ok && !document_->snapshot(u, snapshot_failed, wire::kMaxModelBytes)) {
                    snapshot_failed = "the engine could not send its document: " + snapshot_failed;
                }
                break;
            }
            case ModelAction::LoadPart: {
                if (!load_parts_) {
                    load_parts_ = std::make_unique<model::LoadParts>(cfg_.midi_max_entries);
                }
                ok = load_refused_.empty() && load_parts_->add(m.op, why);
                if (!ok && load_refused_.empty()) {
                    load_refused_ = "a part of the session was refused: " + why;
                }
                if (!load_refused_.empty()) why = load_refused_;
                reply(m.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? "" : why);
                return;
            }
            case ModelAction::FlushPluginState:
                // Its updates are sent as it makes them, before this reply.
                ok = flush_plugin_state(m.op, why);
                reply(m.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? "" : why);
                return;
            case ModelAction::Save:
                ok = save(m.op, why);
                reply(m.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? "" : why);
                return;
            case ModelAction::SaveAs:
                // The SessionFolder event, when it moved, goes before the reply.
                ok = save_as(m.op, why);
                reply(m.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? "" : why);
                return;
        }
        reply(m.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? "" : why,
              restored_at);
        if (!ok) return;
        if (snapshot_failed.empty()) {
            broadcast(u);
        } else {
            EngineEvent e;
            e.kind = EventKind::Notice;
            e.text = snapshot_failed;
            post_event(e);
        }
        std::vector<model::Id> order_after;
        for (const auto& t : document_->current().edit->tracks) order_after.push_back(t->id);
        // The arm goes with its track, as the engine's does once the plan
        // that moves them plays (ADR-0023 §4); another session's tracks
        // are not these.
        if (!opens && m.action != ModelAction::Resync) {
            carry_arms(order_before, order_after);
        }
        const model::MixState& mix_after = document_->current().mix;
        if (mix_changed || !(mix_after.bus == mix_before.bus) ||
            !(mix_after.tracks == mix_before.tracks) || order_after != order_before) {
            apply_mix();
        }
        if (opens) {
            // Another session, other hosts: nothing scripted for the old
            // inserts belongs to it, even where an id is the same.
            editor_moved_.clear();
            plugin_state_.clear();
            plugin_values_.clear();
            faults_.clear();
            misses_.clear();
            // The last session's offer is not this one's.
            withdraw_recovered();
            offer_recovered();
        }
        if (m.action != ModelAction::Resync) refresh_faults(opens);
        if (m.action != ModelAction::Resync) follow_editors(opens);
    }
}

// The same handlers, refusals and words as engine/control's
// install_session_commands(); the conformance suite holds both to them.
// The refusals the contract defines (api/elastic.h), against the region in
// the fake's document; then recorded, with nothing rendered.
bool FakeEngine::elastic(const CommandRequest& r, std::string& why) {
    ElasticRequest req;
    if (!parse_elastic_request(r.argument, req, why)) return false;
    const model::Region* region = nullptr;
    for (const auto& t : document_->current().edit->tracks) {
        for (const auto& p : t->playlists) {
            for (const model::Region& g : p->regions) {
                if (g.id == req.region) region = &g;
            }
        }
    }
    if (region == nullptr) {
        why = "region " + std::to_string(req.region) + " is not an audio region of this session";
        return false;
    }
    if (!validate_elastic_request(req, region->length, why)) return false;
    elastic_log_.push_back(std::move(req));
    return true;
}

bool FakeEngine::command(const CommandRequest& r, std::string& why) {
    const bool recording = mode_ == TransportState::Recording;
    // The transport moves from where the playhead stands now.
    const auto move = [&](TransportState to) {
        position_ = playhead();
        moved_ns_ = now();
        mode_ = to;
    };
    const auto start = [&]() {
        if (measuring_) {
            why = "a latency measurement is running; cancel it or let it finish before recording";
            return false;
        }
        if (save_as_copying_) {
            why = "a Save As is still copying the session to its new folder; record once it has finished";
            return false;
        }
        // Asked for now, so no longer ready, whether it starts or not.
        record_ready_ = false;
        if (std::find(armed_.begin(), armed_.end(), true) == armed_.end()) {
            why = "no track is armed";
            return false;
        }
        // A punch range set keeps the take inside it, as the real engine's
        // start_punch() does: one that ends at or before the playhead would
        // record only handle, or outside the range PUNCH shows lit.
        const auto& range = document_->current().settings.transport.punch;
        const uint64_t at = playhead();
        if (range[0] >= 0 && range[1] > range[0] && static_cast<uint64_t>(range[1]) <= at) {
            why = "the punch range ends at " + frame_text(static_cast<uint64_t>(range[1])) +
                  ", before the playhead at " + frame_text(at);
            return false;
        }
        if (hold_record_) {
            record_requested_ = true;
            return true;
        }
        move(TransportState::Recording);
        take_folders_[take_] = folder_;
        return true;
    };
    // Failed reports the take, not the stop, as the real one does.
    const auto finish = [&]() {
        move(TransportState::Stopped);
        const bool failed = failed_take_ == take_ && take_failed_shown_;
        if (failed) why = take_file(take_) + ": no space left on device";
        if (hold_closing_) closing_take_ = static_cast<int>(take_);
        ++take_;
        return !failed;
    };
    // A roll is not a take: stopping it closes no file and uses no number.
    const auto stop = [&]() {
        record_requested_ = false;
        record_ready_ = false;
        if (recording) return finish();
        if (mode_ == TransportState::Rolling) move(TransportState::Stopped);
        return true;
    };
    const auto play = [&]() {
        if (mode_ == TransportState::Stopped) move(TransportState::Rolling);
        return true;
    };
    const std::string& id = r.command;
    if (id.compare(0, 8, "latency.") == 0) return latency_command(r, why);
    if (id == kLtcSyncCommand) return ltc_command(r, why);
    if (id == kCommandLoudnessMonitorSource || id == kCommandLoudnessMonitorReset) {
        return loudness_command(r, why);
    }
    if (id == kCommandBalanceAnalysisSet || id == kCommandBalanceAnalysisReset) {
        return balance_command(r, why);
    }
    // The words of engine/control's handlers. The fake renders nothing: it
    // says Running, then Done on the next poll, so an interface can be
    // driven; the render is test_bounce's.
    if (id == "mix.bounce") {
        BounceOptions o;
        if (!parse_bounce_argument(r.argument, o, why)) return false;
        const bool sourced = o.source.kind != BounceSourceKind::Main || o.each;
        if (sourced && std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                                 std::string(kCapabilityBounceSource)) == cfg_.capabilities.end()) {
            why = std::string("mix.bounce: unknown word \"") +
                  (o.source.kind != BounceSourceKind::Main ? "source" : "each") + "\"";
            return false;
        }
        // As an engine without ADR-0302 does: the word is unknown to it.
        if (o.preroll != 0 && std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                                        std::string(kCapabilityBounceRange)) ==
                                  cfg_.capabilities.end()) {
            why = "mix.bounce: unknown word \"preroll\"";
            return false;
        }
        if (o.stop_on_dropout && std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                                           std::string(kCapabilityBounceDropouts)) ==
                                     cfg_.capabilities.end()) {
            why = "mix.bounce: unknown word \"stop_on_dropout\"";
            return false;
        }
        // ADR-0315: as an engine without tap=prefader does.
        if (o.pre_fader && std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                                     std::string(kCapabilityBouncePreFader)) == cfg_.capabilities.end()) {
            why = "mix.bounce: unknown word \"tap\"";
            return false;
        }
        // ADR-0389: as an engine without before= does.
        if (o.before_insert != 0 && std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                                              std::string(kCapabilityBounceBeforeInsert)) == cfg_.capabilities.end()) {
            why = "mix.bounce: unknown word \"before\"";
            return false;
        }
        if (recording) {
            why = "stop recording before bouncing";
            return false;
        }
        if (bounce_running_) {
            why = "a bounce is already running; cancel it or wait for it";
            return false;
        }
        if (o.mode == BounceMode::RealTime && mode_ != TransportState::Stopped) {
            why = "stop the transport before bouncing in real time";
            return false;
        }
        bounce_running_ = true;
        bounce_age_ = 0;
        stems_folder_.clear();
        bounce_file_ = o.file;
        last_bounce_ = o;
        // each=1 runs the stems plan (ADR-0263): a folder, one file per id.
        if (o.each) {
            stems_folder_ = stems_folder(o.name.empty() ? std::string("Untitled") : o.name);
            stems_files_ = o.source.ids.size();
        }
        announce_bounce(static_cast<uint32_t>(BounceState::Running), 500, "");
        return true;
    }
    // engine/control's stems_commands.cpp, its words; one export at a time,
    // so it shares the bounce's running flag and its cancel.
    if (id == "mix.stems") {
        StemsOptions o;
        if (!parse_stems_argument(r.argument, o, why)) return false;
        if (bounce_running_) {
            why = "a bounce or a stem export is already running; cancel it or wait for it";
            return false;
        }
        if (recording) {
            why = "stop recording before exporting stems";
            return false;
        }
        bounce_running_ = true;
        bounce_age_ = 0;
        stems_folder_ = stems_folder(o.base.name.empty() ? std::string("Untitled") : o.base.name);
        stems_files_ = o.tracks.empty() ? 1 : o.tracks.size();
        announce_bounce(static_cast<uint32_t>(BounceState::Running), 500, "");
        return true;
    }
    if (id == "mix.bounce_cancel") {
        if (!bounce_running_) {
            why = "no bounce is running";
            return false;
        }
        bounce_running_ = false;
        announce_bounce(static_cast<uint32_t>(BounceState::Cancelled), 0,
                        "the bounce was cancelled; no file was kept");
        return true;
    }
    // The words of engine/control's handler. The fake renders and edits
    // nothing: it answers the request and says Running, then Done, so an
    // interface can be driven; the render itself is test_consolidate's.
    if (id == "session.consolidate") {
        ConsolidateArgument a;
        if (!parse_consolidate_argument(r.argument, a, why)) return false;
        if (!a.extra.empty() && !consolidate_batch_enabled_) {
            why = kConsolidateOneTrackRefusal;
            return false;
        }
        if (recording) {
            why = "stop recording before consolidating; nothing was consolidated";
            return false;
        }
        if (consolidate_running_) {
            why = "a consolidate is already running";
            return false;
        }
        // Running now and Done on the next poll, so an interface sees both
        // and a cancel has a poll to arrive in.
        consolidate_running_ = true;
        consolidate_age_ = 0;
        consolidate_track_ = a.track;
        consolidate_log_.push_back(std::move(a));
        announce_consolidate(kConsolidateRunning, 500);
        return true;
    }
    if (id == "session.consolidate_cancel") {
        if (!consolidate_running_) {
            why = "no consolidate is running";
            return false;
        }
        consolidate_running_ = false;
        announce_consolidate(kConsolidateCancelled, 0);
        return true;
    }
    // Render in place (ADR-0051): like the bounce above, Running then Done.
    // The real engine renders the track's chain; the fake has no document to
    // put the file in, so insert=<id> (ADR-0087) is read and not checked. It
    // is read as the engine does: only by one announcing track.render.insert.
    if (id == "track.freeze" || id == "track.commit" || id == "track.process_selection") {
        RenderOptions o;
        const bool one_insert =
            std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                      std::string(kCapabilityRenderInsert)) != cfg_.capabilities.end();
        const bool read = one_insert ? parse_render_argument(id, r.argument, o, why)
                                     : parse_render_argument(r.argument, o, why);
        if (!read) return false;
        if (id == "track.process_selection" && o.end == 0) {
            why = "select a range to process";
            return false;
        }
        if (recording) {
            why = "stop recording before rendering a track";
            return false;
        }
        if (render_running_ || bounce_running_) {
            why = "a render is already running; cancel it or wait for it";
            return false;
        }
        if (mode_ != TransportState::Stopped) {
            why = "stop the transport before rendering a track";
            return false;
        }
        render_running_ = true;
        render_age_ = 0;
        render_track_ = o.track;
        announce_render(static_cast<uint32_t>(RenderState::Running), 500, "");
        return true;
    }
    if (id == "track.unfreeze") {
        RenderOptions o;
        return parse_render_argument(r.argument, o, why);
    }
    if (id == "track.render_cancel") {
        if (!render_running_) {
            why = "no render is running";
            return false;
        }
        render_running_ = false;
        announce_render(static_cast<uint32_t>(RenderState::Cancelled), 0,
                        "the render was cancelled; nothing was changed");
        return true;
    }
    if (id == kCommandOpenPluginEditor || id == kCommandClosePluginEditor) return editor_command(r, why);
    if (id == kCommandWatchPluginGraph || id == kCommandUnwatchPluginGraph) {
        // The fake has no plug-in hosts, so no spectrum to compute: it keeps
        // the engine's refusals of the argument and nothing else (ADR-0272).
        uint64_t insert = 0;
        return parse_graph_insert(r.argument, insert, why);
    }
    if (id == "audio.device.list" || id == "audio.device.select") return audio_device_command(r, why);
    if (id == "audio.output.select") return audio_output_command(r, why);
    if (id == "session.place_recovered") return place_recovered(why);
    if (id == "session.leave_recovered") {
        if (offered_.empty()) {
            why = "no recovered takes are waiting to be placed";
            return false;
        }
        model::SetSettings op{document_->current().settings};
        std::set<std::string> left(op.settings.left_takes.begin(), op.settings.left_takes.end());
        for (const RecoveredTake& t : offered_) left.insert(t.path);
        if (left.size() != op.settings.left_takes.size()) {
            op.settings.left_takes.assign(left.begin(), left.end());
            model::ReplicationUpdate u;
            if (!document_->apply(model::Operation{std::move(op)}, u, why)) {
                why = "the takes could not be remembered as left: " + why;
                return false;
            }
            broadcast(u);
        }
        withdraw_recovered();
        return true;
    }
    if (id == "transport.toggle_record") return recording ? finish() : start();
    if (id == "transport.record") return recording ? true : start();
    if (id == "transport.punch") {
        if (!recording) return start();
        move(TransportState::Rolling);
        if (hold_closing_) closing_take_ = static_cast<int>(take_);
        ++take_;
        return true;
    }
    if (id == "transport.stop") return stop();
    // As engine/control's (ADR-0009 update of 2026-11-01, record-ready).
    if (id == "transport.record_ready") {
        if (recording) return true;
        if (record_requested_) {
            record_requested_ = false;
            return true;
        }
        if (mode_ != TransportState::Stopped) {
            why = "the transport is playing: stop first, then press Record";
            return false;
        }
        if (record_ready_) {
            record_ready_ = false;
            return true;
        }
        if (std::find(armed_.begin(), armed_.end(), true) == armed_.end()) {
            why = "no track is armed: arm a track, then press Record";
            return false;
        }
        record_ready_ = true;
        return true;
    }
    if (id == "transport.toggle_click") {
        transport_flags_ ^= kTransportClick;
        return true;
    }
    if (id == "transport.toggle_count_off") {
        transport_flags_ ^= kTransportCountOff;
        return true;
    }
    // ADR-0394: allowed at any time, a take included.
    if (id == "monitor.toggle_mute") {
        transport_flags_ ^= kTransportMonitorMute;
        return true;
    }
    if (id == "monitor.toggle_mono") {
        transport_flags_ ^= kTransportMonitorMono;
        return true;
    }
    if (id == "monitor.toggle_low_latency") {
        transport_flags_ ^= kTransportLowLatency;
        return true;
    }
    // ADR-0190: allowed mid-take, as Session::set_varispeed is; a refusal
    // keeps the ratio that was.
    if (id == kVarispeedCommand) return parse_varispeed(r.argument, varispeed_, why);
    // As the engine's: the selection becomes the range when loop playback
    // or loop record turns on, and turning either off keeps the range;
    // Cycle sets both from loop playback's and takes the selection only
    // when no range is set, refusing with neither; cycle_selection always
    // takes it and turns both on.
    if (id == "transport.toggle_loop" || id == "transport.toggle_loop_record" ||
        id == "transport.toggle_cycle" || id == "transport.cycle_selection") {
        model::SetSettings op{document_->current().settings};
        model::Transport& tr = op.settings.transport;
        const bool cycle = id == "transport.toggle_cycle";
        bool take = !r.argument.empty();
        if (id == "transport.cycle_selection") {
            if (!take) {
                why = "no selection to set the cycle area from";
                return false;
            }
            tr.loop_playback = tr.loop_record = true;
        } else {
            bool& mode = id == "transport.toggle_loop_record" ? tr.loop_record : tr.loop_playback;
            mode = !mode;
            if (cycle) tr.loop_record = tr.loop_playback;
            take = take && mode && (!cycle || tr.loop[1] <= tr.loop[0]);
            if (cycle && mode && tr.loop[1] <= tr.loop[0] && !take) {
                why = "no cycle area: select a range first";
                return false;
            }
        }
        if (take) {
            uint64_t from = 0;
            uint64_t to = 0;
            if (!parse_play_range(r.argument, from, to, why)) return false;
            tr.loop = {{static_cast<model::Frames>(from), static_cast<model::Frames>(to)}};
        }
        model::ReplicationUpdate u;
        if (!document_->apply(model::Operation{std::move(op)}, u, why)) return false;
        broadcast(u);
        return true;
    }
    if (model::is_click_strip_command(id)) {
        model::SetSettings op{document_->current().settings};
        if (!model::edit_click_strip(id, r.argument, model::kMaxOutputChannels, op.settings.click,
                                     why)) {
            return false;
        }
        model::ReplicationUpdate u;
        if (!document_->apply(model::Operation{std::move(op)}, u, why)) return false;
        broadcast(u);
        return true;
    }
    if (id == "transport.punch_selection" || id == "transport.clear_punch" ||
        id == "transport.set_pre_roll" || id == "transport.set_post_roll" ||
        id == "transport.toggle_input_only" || id == "transport.toggle_pre_post_roll" ||
        id == "transport.toggle_quick_punch") {
        const model::SessionSettings& was = document_->current().settings;
        model::SetSettings op{was};
        if (!edit_transport_field(id, op.settings.transport, op.settings.sample_rate, r.argument,
                                  why)) {
            return false;
        }
        if (recording) {
            why = take_punch_refusal(was.transport, op.settings.transport);
            if (!why.empty()) return false;
        }
        model::ReplicationUpdate u;
        if (!document_->apply(model::Operation{std::move(op)}, u, why)) return false;
        broadcast(u);
        return true;
    }
    const auto locate = [&](uint64_t frame) {
        if (recording) {
            why = "locate during a take is not supported yet; stop first";
            return false;
        }
        position_ = frame;
        moved_ns_ = now();
        // Record-ready survives a locate, as in Pro Tools (ADR-0009 update
        // of 2026-12-03): Record, click where the take starts, Play.
        return true;
    };
    // A range is checked as the engine checks it and rolls from its start;
    // the fake keeps no pre-roll or post-roll, so it neither starts earlier
    // nor stops by itself.
    const auto roll = [&]() {
        if (r.argument.empty()) return play();
        uint64_t from = 0;
        uint64_t to = 0;
        if (!parse_play_range(r.argument, from, to, why)) return false;
        return locate(from) && play();
    };
    // Ready, Play is the take, from the document's punch range and not the
    // argument's play range.
    const bool stopped = mode_ == TransportState::Stopped;
    if ((id == "transport.play" || id == "transport.toggle_play") && stopped && record_ready_ &&
        !record_requested_) {
        return start();
    }
    // ADR-0361 section 3, as engine/control's: never a take, refused while
    // one runs, waits, or (for start) is record-ready.
    if (id == "transport.playback_start" || id == "transport.playback_stop") {
        const bool start_cmd = id == "transport.playback_start";
        if (mode_ == TransportState::Recording || record_requested_ || (start_cmd && record_ready_)) {
            why = "a take is running or about to start; the phone cannot play or stop it";
            return false;
        }
        if (start_cmd && measuring_) {
            why = "a latency measurement is running; play once it has finished";
            return false;
        }
        if (start_cmd) return stopped ? play() : true;
        return record_ready_ ? true : stop();
    }
    if (id == "transport.play") return stopped ? roll() : true;
    if (id == "transport.toggle_play") return stopped ? roll() : stop();
    if (id == "transport.return_to_zero") return locate(0);
    if (id == "transport.locate") {
        uint64_t frame = 0;
        if (!parse_locate_frame(r.argument, frame, why)) return false;
        return locate(frame);
    }

    const auto take_running = [&]() {
        if (recording) why = "arming cannot change during a take; stop first";
        return recording;
    };
    if (id == "track.toggle_arm") {
        if (r.target < 0) {
            why = "no track given, and there is no selection yet";
            return false;
        }
        const auto idx = static_cast<std::size_t>(r.target);
        if (idx >= armed_.size()) {
            why = "there is no track " + std::to_string(idx + 1);
            return false;
        }
        if (take_running()) return false;
        // As the engine (may_arm_track): not a MIDI or instrument track, which
        // records no audio in this version, nor a record-safe one.
        if (!armed_[idx] && !model::may_record_arm(document_->current(), idx, why)) return false;
        armed_[idx] = !armed_[idx];
        return true;
    }
    if (id == "meters.reset") {
        // Nothing to reset: the fake's levels are synthetic. The argument is
        // judged as the engine judges it.
        const std::string& a = r.argument;
        if (a.empty() || a == "all" || a == "master") return true;
        std::size_t used = 0;
        unsigned long idx = 0;
        try {
            idx = std::stoul(a, &used);
        } catch (const std::exception&) {
            used = 0;
        }
        if (used == 0 || used != a.size()) {
            why = "meters.reset takes all, master or a track index, not \"" + a + "\"";
            return false;
        }
        if (idx >= armed_.size()) {
            why = "there is no track " + std::to_string(idx + 1);
            return false;
        }
        return true;
    }
    if (id == "track.disarm_all") {
        if (take_running()) return false;
        armed_.assign(armed_.size(), false);
        return true;
    }
    if (id == "track.arm_all") {
        if (take_running()) return false;
        // As the engine: every track that may record; a refused one is left
        // as it is, and an Arm All that arms nothing is refused.
        std::size_t skipped = 0;
        std::string first_refusal;
        for (std::size_t i = 0; i < armed_.size(); ++i) {
            std::string refused;
            if (!model::may_record_arm(document_->current(), i, refused)) {
                if (skipped++ == 0) first_refusal = refused;
                continue;
            }
            armed_[i] = true;
        }
        if (skipped != 0 && skipped == armed_.size()) {
            why = "no track can be armed: " + first_refusal;
            return false;
        }
        return true;
    }
    why = "not handled";
    return false;
}

// The server holds the last Bounce event for a client that attaches later;
// so does the fake.
void FakeEngine::announce_bounce(uint32_t state, uint32_t permille, const std::string& text) {
    EngineEvent e;
    e.kind = EventKind::Bounce;
    e.frame = permille;
    e.flags = state;
    e.text = text;
    if (state == static_cast<uint32_t>(BounceState::Done) ||
        state == static_cast<uint32_t>(BounceState::FinishedWithDropouts)) {
        e.insert = stems_folder_.empty() ? 48000 : stems_files_;
    }
    bounce_event_.clear();
    wire::encode(e, bounce_event_);
    post_event(e);
}

void FakeEngine::check_bounce() {
    if (!bounce_running_) return;
    if (bounce_age_++ < 1) return;
    bounce_running_ = false;
    const std::string ext = bounce_file_ == BounceFile::Bwf ? "wav" : bounce_file_word(bounce_file_);
    const bool reports = std::find(cfg_.capabilities.begin(), cfg_.capabilities.end(),
                                   std::string(kCapabilityBounceDropouts)) !=
                         cfg_.capabilities.end();
    if (!stems_folder_.empty() || !reports) {
        announce_bounce(static_cast<uint32_t>(BounceState::Done), 1000,
                        stems_folder_.empty() ? "Bounced Files/Bounce_01." + ext : stems_folder_);
        return;
    }
    const std::string rel = "Bounced Files/Bounce_01." + ext;
    std::string text;
    const BounceState state =
        bounce_finish(rel, std::string(kFakeSessionDir) + "/" + rel, bounce_dropout_count_,
                      bounce_dropouts_, last_bounce_.stop_on_dropout, text, bounce_measure_);
    announce_bounce(static_cast<uint32_t>(state), state == BounceState::Failed ? 0 : 1000, text);
}

// The server holds the last Consolidate event for a client that attaches
// later; so does the fake.
void FakeEngine::announce_consolidate(uint32_t state, uint32_t permille) {
    EngineEvent e;
    e.kind = EventKind::Consolidate;
    e.insert = consolidate_track_;
    e.frame = permille;
    e.flags = state;
    if (state == kConsolidateCancelled) e.text = "consolidate was cancelled; nothing was changed";
    consolidate_event_.clear();
    wire::encode(e, consolidate_event_);
    post_event(e);
}

void FakeEngine::check_consolidate() {
    if (!consolidate_running_) return;
    if (consolidate_age_++ < 1) return;
    consolidate_running_ = false;
    announce_consolidate(kConsolidateDone, 1000);
}

void FakeEngine::announce_render(uint32_t state, uint32_t permille, const std::string& text) {
    EngineEvent e;
    e.kind = EventKind::Render;
    e.frame = permille;
    e.insert = render_track_;
    e.flags = state;
    e.text = text;
    render_event_.clear();
    wire::encode(e, render_event_);
    post_event(e);
}

void FakeEngine::check_render() {
    if (!render_running_) return;
    if (render_age_++ < 1) return;
    render_running_ = false;
    announce_render(static_cast<uint32_t>(RenderState::Done), 1000, "Track rendered");
}

void FakeEngine::announce_latency() {
    EngineEvent e;
    e.kind = EventKind::Latency;
    e.frame = latency_;
    e.insert = cfg_.latency_outputs;
    e.flags = latency_flags(latency_source_, latency_status_);
    e.text = latency_text_;
    post_event(e);
}

// As engine/control's handlers, in the same words; the probe itself is
// LatencyProbe's, held to engine/core's tests.
bool FakeEngine::latency_command(const CommandRequest& r, std::string& why) {
    const auto fixed = [&]() {
        if (mode_ != TransportState::Recording) return false;
        why = "the round trip cannot change during a take; stop the take first";
        return true;
    };
    if (r.command == "latency.measure") {
        if (fixed()) return false;
        if (measuring_) {
            why = "a latency measurement is already running; cancel it first";
            return false;
        }
        uint32_t output = 0;
        uint32_t input = 0;
        if (!parse_latency_ports(r.argument, output, input, why)) return false;
        measuring_ = true;
        cancel_asked_ = false;
        measure_output_ = output;
        measure_input_ = input;
        measure_start_ns_ = now();
        pings_said_ = 0;
        latency_status_ = LatencyStatus::Measuring;
        latency_text_ = "measuring out_" + std::to_string(output) + " to in_" +
                        std::to_string(input) + ": 0 of 3 pings";
        announce_latency();
        return true;
    }
    if (r.command == "sample.edit") {
        // The fake engine has no audio files to copy; saying so is the honest
        // answer, and the interface holds it as a notice.
        why = "this engine has no audio files to edit; nothing was edited";
        return false;
    }
    if (r.command == "latency.cancel") {
        if (!measuring_) {
            why = "no latency measurement is running";
            return false;
        }
        cancel_asked_ = true;
        return true;
    }
    if (r.command == "latency.set") {
        if (fixed()) return false;
        if (measuring_) {
            why = "a latency measurement is running; cancel it to set the round trip by hand";
            return false;
        }
        uint64_t frames = 0;
        if (!parse_locate_frame(r.argument, frames, why)) return false;
        if (frames > cfg_.sample_rate) {
            why = "a round trip of " + std::to_string(frames) +
                  " frames is over one second, longer than any interface's";
            return false;
        }
        latency_ = static_cast<uint32_t>(frames);
        latency_source_ = LatencySource::Manual;
        announce_latency();
        return true;
    }
    why = "not handled";
    return false;
}

void FakeEngine::check_latency() {
    if (!measuring_) return;
    const auto finish = [&](LatencyStatus status, std::string text) {
        measuring_ = false;
        latency_status_ = status;
        latency_text_ = std::move(text);
        announce_latency();
    };
    if (cancel_asked_) {
        finish(LatencyStatus::Cancelled, "cancelled");
        return;
    }
    if (measure_output_ > cfg_.latency_outputs || measure_input_ > cfg_.tracks) {
        finish(LatencyStatus::NoPort, "the probe's output or input is not one the backend has");
        return;
    }
    const uint64_t elapsed = now() - measure_start_ns_;
    if (elapsed < cfg_.measure_ns) {
        const uint32_t heard =
            static_cast<uint32_t>(3 * elapsed / std::max<uint64_t>(cfg_.measure_ns, 1));
        if (heard != pings_said_) {
            pings_said_ = heard;
            latency_text_ = "measuring out_" + std::to_string(measure_output_) + " to in_" +
                            std::to_string(measure_input_) + ": " + std::to_string(heard) +
                            " of 3 pings";
            announce_latency();
        }
        return;
    }
    const Config::LatencyCable& cable = cfg_.latency_cable;
    if (cable.output == 0 || cable.output != measure_output_ || cable.input != measure_input_) {
        finish(LatencyStatus::NoSignal,
               "no arrival heard (arrival silence, floor silence): is the output cabled to "
               "the input, and the input's gain up?");
        return;
    }
    char ms[32];
    std::snprintf(ms, sizeof ms, "%.2f ms",
                  cfg_.sample_rate ? 1000.0 * cable.frames / cfg_.sample_rate : 0.0);
    std::string text = "round trip " + std::to_string(cable.frames) + " frames (" + ms +
                       "), 3 pings within 0 frame(s), arrival -20.0 dBFS, floor silence";
    if (mode_ == TransportState::Recording) {
        text += "; not applied: the round-trip latency cannot change during a take";
    } else {
        latency_ = cable.frames;
        latency_source_ = LatencySource::Measured;
    }
    finish(LatencyStatus::Measured, std::move(text));
}

void FakeEngine::publish() {
    if (!alive()) return;
    const uint64_t t1 = now();
    const uint64_t t0 = std::max(last_publish_ns_, t1 >= 1'000'000'000 ? t1 - 1'000'000'000 : 0);
    last_publish_ns_ = t1;

    TransportFields tf;
    tf.state = mode_;
    tf.take = take_;
    tf.playhead = playhead();
    tf.xruns = xruns_;
    tf.clock_steps = clock_steps_;
    tf.overruns = overruns_;
    tf.health_flags = health_;
    tf.inputs_connected = inputs_connected_ ? cfg_.tracks : 0;
    tf.buffer_frames = cfg_.buffer_frames;
    tf.transport_flags = transport_flags_ | (record_ready_ ? kTransportRecordReady : 0u);
    tf.playback_misses = playback_misses_;

    std::vector<TrackFields> tracks(cfg_.tracks);
    std::vector<float> peaks(cfg_.tracks, 0.0f);
    const double a = static_cast<double>(t0 - std::min(t0, start_ns_)) * 1e-9;
    const double b = static_cast<double>(t1 - std::min(t1, start_ns_)) * 1e-9;
    for (uint32_t i = 0; i < cfg_.tracks; ++i) {
        float peak = 0.0f;
        if (scripted_[i] >= 0.0f) {
            peak = scripted_[i];
        } else if (cfg_.signal && !silent_[i]) {
            // The engine's peak is the maximum of every sample since the
            // last publish; the envelope sampled each millisecond is close
            // enough, and a transient between two publishes still shows.
            for (double t = a; t <= b; t += 0.001) peak = std::max(peak, level_at(i, t));
            peak = std::max(peak, level_at(i, b));
        }
        if (peak >= 1.0f) ++clips_[i];
        peaks[i] = peak;
        tracks[i].flags =
            (armed_[i] ? kTrackArmed : 0u) | (muted_[i] ? kTrackMuted : 0u) |
            (input_monitor_[i] ? kTrackInputMonitor : 0u) |
            (inputs_connected_ ? kTrackInputConnected : 0u);
        tracks[i].gain = gain_[i];
        tracks[i].clip_count = clips_[i];
    }
    insert_fields(tracks.data(), cfg_.tracks, tf);
    float loudest = 0.0f;
    // Layout 7: the level times the published gain, as the engine's meter
    // reads it after the fader; the fake has no pan, so both sides.
    std::vector<float> post(std::size_t{cfg_.tracks} * kPostPeakSides, 0.0f);
    for (uint32_t i = 0; i < cfg_.tracks; ++i) {
        const float p = muted_[i] ? 0.0f : peaks[i] * gain_[i];
        for (uint32_t side = 0; side < kPostPeakSides; ++side) post[i * kPostPeakSides + side] = p;
        loudest = std::max(loudest, p);
    }
    float bus[kBusPeakSides];
    for (uint32_t side = 0; side < kBusPeakSides; ++side) {
        bus[side] = bus_peaks_[side] >= 0.0f ? bus_peaks_[side] : loudest;
    }
    writer_.publish(tf, tracks.data(), peaks.data(), bus, post.data());
    publish_loudness_tap(t0, t1);
}

// As engine/control's LtcSyncControl: the shared parser and checks, the
// refusal held in the event until the next accepted request.
bool FakeEngine::ltc_command(const CommandRequest& r, std::string& why) {
    LtcSyncSettings settings;
    bool ok = parse_ltc_sync(r.argument, settings, why);
    if (ok) {
        const model::Fps fps = document_->current().settings.timecode.fps;
        LtcSyncRate rate = LtcSyncRate::Fps25;
        bool carried = true;
        std::string name;
        switch (fps) {
            case model::Fps::F24: rate = LtcSyncRate::Fps24; break;
            case model::Fps::F25: rate = LtcSyncRate::Fps25; break;
            case model::Fps::F29_97df: rate = LtcSyncRate::Fps2997Drop; break;
            case model::Fps::F30: rate = LtcSyncRate::Fps30; break;
            case model::Fps::F23_976: carried = false; name = "23.976"; break;
            case model::Fps::F29_97: carried = false; name = "29.97 non-drop"; break;
        }
        if (carried) name = ltc_rate_text(rate);
        ok = check_ltc_sync(settings, cfg_.tracks, cfg_.outputs, carried ? &rate : nullptr, name, why);
    }
    if (ok) {
        ltc_ = LtcSyncReport{};
        ltc_.settings = settings;
        ltc_.status = settings.mode == LtcSyncMode::Chase      ? LtcSyncStatus::NoSignal
                      : settings.mode == LtcSyncMode::Generate ? LtcSyncStatus::Idle
                                                               : LtcSyncStatus::Off;
    } else {
        ltc_.reason = why;
    }
    post_event(ltc_sync_event(ltc_));
    return ok;
}

}  // namespace sonora::api::testing
