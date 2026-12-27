// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/device_binding.h"

#include <algorithm>
#include <utility>

namespace sonora {

InterfaceMap::InterfaceMap(std::vector<backend::DeviceInfo> present, const std::string& master_key) {
    backend::number_devices(present);
    uint32_t in = 0;
    uint32_t out = 0;
    for (const backend::DeviceInfo& d : present) {
        InterfaceSlot s;
        s.unit_key = d.id.unit_key;
        s.number = d.display_index;
        s.first_input = in;
        s.inputs = d.in_channels;
        s.first_output = out;
        s.outputs = d.out_channels;
        s.reported_in_latency = d.reported_in_latency;
        s.reported_out_latency = d.reported_out_latency;
        in += d.in_channels;
        out += d.out_channels;
        if (!master_key.empty() && s.unit_key == master_key) {
            master_ = static_cast<uint32_t>(slots_.size());
        }
        slots_.push_back(std::move(s));
    }
}

const InterfaceSlot* InterfaceMap::find(const std::string& unit_key) const {
    for (const InterfaceSlot& s : slots_) {
        if (s.unit_key == unit_key) return &s;
    }
    return nullptr;
}

uint32_t InterfaceMap::total_inputs() const {
    return slots_.empty() ? 0 : slots_.back().first_input + slots_.back().inputs;
}

uint32_t InterfaceMap::total_outputs() const {
    return slots_.empty() ? 0 : slots_.back().first_output + slots_.back().outputs;
}

uint32_t InterfaceMap::global_input(const std::string& unit, uint32_t channel) const {
    if (slots_.empty()) return channel;
    const InterfaceSlot* s = unit.empty() ? &slots_[master_] : find(unit);
    if (s == nullptr || channel >= s->inputs) return kUnboundInput;
    return s->first_input + channel;
}

std::string InterfaceMap::unbound_reason(const std::string& unit, uint32_t channel) const {
    if (slots_.empty()) return {};
    const InterfaceSlot* s = unit.empty() ? &slots_[master_] : find(unit);
    if (s == nullptr) {
        return "its interface is not connected; it records from no input until that interface "
               "returns";
    }
    if (channel >= s->inputs) {
        return interface_name(s->number) + " has " + std::to_string(s->inputs) +
               " inputs, not input " + std::to_string(channel + 1);
    }
    return {};
}

bool InterfaceMap::operator==(const InterfaceMap& o) const {
    if (master_ != o.master_ || slots_.size() != o.slots_.size()) return false;
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        const InterfaceSlot& a = slots_[i];
        const InterfaceSlot& b = o.slots_[i];
        if (a.unit_key != b.unit_key || a.inputs != b.inputs || a.outputs != b.outputs) return false;
    }
    return true;
}

std::string interface_name(uint32_t number) { return "Interface " + std::to_string(number); }
std::string input_name(uint32_t global) { return "Input " + std::to_string(global + 1); }
std::string output_name(uint32_t global) { return "Output " + std::to_string(global + 1); }

namespace {

// The channel a track's input names, or none for a track that takes none.
bool track_input(const model::Snapshot& snapshot, const model::TrackEdit& t,
                 const model::TrackMix*& mix) {
    if (t.kind != model::TrackKind::Audio) return false;
    mix = snapshot.mix.find(t.id);
    return mix != nullptr && !mix->input.empty();
}

// Why one of the track's inputs is on no connected interface; empty when all
// are. Both sides of a stereo track: a pair can start on an interface's last
// input.
std::string unbound_input(const InterfaceMap& map, const model::TrackMix& mix) {
    for (const std::uint16_t channel : mix.input) {
        std::string why = map.unbound_reason(mix.input_unit, channel);
        if (!why.empty()) return why;
    }
    return {};
}

}  // namespace

BindingReport bind_tracks(const model::Snapshot& snapshot, const InterfaceMap& map) {
    BindingReport r;
    if (map.empty() || !snapshot.edit) return r;
    for (const auto& t : snapshot.edit->tracks) {
        const model::TrackMix* m = nullptr;
        if (!track_input(snapshot, *t, m)) continue;
        const std::string why = unbound_input(map, *m);
        if (why.empty()) continue;
        r.unbound.push_back({t->id, t->name, m->input_unit, why});
        if (!m->input_unit.empty() && map.find(m->input_unit) == nullptr &&
            std::find(r.missing_units.begin(), r.missing_units.end(), m->input_unit) ==
                r.missing_units.end()) {
            r.missing_units.push_back(m->input_unit);
        }
    }
    return r;
}

std::string missing_interface_notice(const BindingReport& report) {
    if (report.missing_units.empty()) return {};
    std::size_t tracks = 0;
    std::string names;
    for (const UnboundTrack& u : report.unbound) {
        if (u.unit_key.empty() ||
            std::find(report.missing_units.begin(), report.missing_units.end(), u.unit_key) ==
                report.missing_units.end()) {
            continue;
        }
        names += (tracks == 0 ? "\"" : ", \"") + u.name + "\"";
        ++tracks;
    }
    const std::size_t n = report.missing_units.size();
    return std::to_string(n) + (n == 1 ? " interface this session records from is"
                                       : " interfaces this session records from are") +
           " not connected: " + names + " open with input none and are bound again when " +
           (n == 1 ? "it returns" : "they return");
}

std::string unbound_arm_refusal(const model::Snapshot& snapshot, const InterfaceMap& map,
                                std::size_t engine_track) {
    if (map.empty() || !snapshot.edit || engine_track >= snapshot.edit->tracks.size()) return {};
    const model::TrackEdit& t = *snapshot.edit->tracks[engine_track];
    const model::TrackMix* m = nullptr;
    if (!track_input(snapshot, t, m)) return {};
    const std::string why = unbound_input(map, *m);
    if (why.empty()) return {};
    return "cannot arm \"" + t.name + "\": " + why;
}

}  // namespace sonora
