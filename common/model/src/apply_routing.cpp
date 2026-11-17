// SPDX-License-Identifier: GPL-3.0-or-later
//
// apply() for RouteToHardware (ADR-0273), of the family MixOp, and the
// cleanup of implicit output paths that SetOutput, RemoveTrack and
// RemoveBus share with it.
#include <algorithm>

#include "apply_detail.h"

namespace sonora::model {

std::string implicit_path_name(std::uint16_t first, std::uint8_t width) {
    const std::string one = std::to_string(first + 1u);
    return width == 1 ? "Out " + one : "Out " + one + "-" + std::to_string(first + 2u);
}

}  // namespace sonora::model

namespace sonora::model::apply_detail {

namespace {

bool feeds(const std::vector<Send>& sends, Id bus) {
    return std::any_of(sends.begin(), sends.end(), [&](const Send& s) { return s.bus == bus; });
}

bool keys(const std::vector<Insert>& inserts, Id bus) {
    return std::any_of(inserts.begin(), inserts.end(),
                       [&](const Insert& in) { return in.key_bus == bus; });
}

bool in_use(const EditState& edit, const MixState& mix, const Bus& path) {
    for (const auto& t : edit.tracks) {
        if (t->output == path.id || feeds(t->sends, path.id) || keys(t->inserts, path.id)) {
            return true;
        }
    }
    for (const Bus& b : edit.buses) {
        if (b.output == path.id || feeds(b.sends, path.id) || keys(b.inserts, path.id)) {
            return true;
        }
    }
    if (!path.sends.empty() || !path.automation.empty() || !path.inserts.empty()) return true;
    const BusMix* m = mix.find_bus(path.id);
    return m != nullptr && !(m->gain_db == 0.0f && m->pan == 0.0f && !m->mute && !m->solo);
}

}  // namespace

void Applier::prune_implicit_paths(EditState& edit, const MixState& mix) {
    auto& buses = edit.buses;
    for (std::size_t b = buses.size(); b-- > 0;) {
        if (buses[b].implicit && !in_use(edit, mix, buses[b])) {
            buses.erase(buses.begin() + static_cast<std::ptrdiff_t>(b));
        }
    }
}

bool Applier::operator()(const RouteToHardware& op) {
    const std::size_t s = bus_index(op.strip);
    if (s != kNone && before_.edit->buses[s].hardware != kNoHardwareOut) {
        return fail("bus " + bus_name(op.strip) + " is an output path; it plays on the interface");
    }
    if (op.first == kNoHardwareOut) return (*this)(SetOutput{op.strip, kMasterOutput});
    if (op.width < 1 || op.width > 2) return fail("an output path is 1 or 2 outputs wide");
    if (op.first + op.width > kMaxOutputChannels) {
        return fail("an output path plays on outputs 1 to " +
                    str(static_cast<std::uint64_t>(kMaxOutputChannels)));
    }
    const auto& buses = before_.edit->buses;
    const auto on = [&](const Bus& b, bool implicit) {
        return b.hardware == op.first && b.hardware_width == op.width && b.implicit == implicit;
    };
    auto at = std::find_if(buses.begin(), buses.end(), [&](const Bus& b) { return on(b, false); });
    if (at == buses.end()) {
        at = std::find_if(buses.begin(), buses.end(), [&](const Bus& b) { return on(b, true); });
    }
    if (at != buses.end()) return (*this)(SetOutput{op.strip, at->id});

    if (buses.size() >= kMaxBuses) {
        return fail("a session holds at most " + str(static_cast<std::uint64_t>(kMaxBuses)) +
                    " aux buses; " + implicit_path_name(op.first, op.width) +
                    " needs one more. Remove an unused bus first");
    }
    Snapshot work = before_;
    auto edit = std::make_shared<EditState>(*before_.edit);
    Bus path;
    path.id = before_.next_id;
    path.name = implicit_path_name(op.first, op.width);
    path.hardware = op.first;
    path.hardware_width = op.width;
    path.implicit = true;
    edit->buses.push_back(std::move(path));
    work.edit = std::move(edit);
    BusMix mix;
    mix.bus = before_.next_id;
    set_bus_mix(work.mix, mix);
    work.next_id = before_.next_id + 1;
    // SetOutput's own checks (a MIDI track, an unknown strip) decide; on a
    // refusal the new bus goes with the rest of `work`.
    Applier route(work, after_, error_, in_fold_);
    return route(SetOutput{op.strip, work.next_id - 1});
}

}  // namespace sonora::model::apply_detail
