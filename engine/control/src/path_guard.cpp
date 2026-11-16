// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/path_guard.h"

namespace sonora {

namespace {

bool shares(std::uint32_t a_first, std::uint32_t a_width, std::uint32_t b_first,
            std::uint32_t b_width) {
    return a_first < b_first + b_width && b_first < a_first + a_width;
}

bool on_master(const model::Snapshot& at, std::uint16_t first) {
    for (const std::uint16_t ch : at.mix.bus.outputs) {
        if (shares(first, 2, ch, 1)) return true;
    }
    return false;
}

// A stereo pair from an even output, clear of the Master and of every path
// but `self` (0: none) and, for a route, the path it would reuse.
bool playable(const model::Snapshot& at, std::uint16_t first, std::uint8_t width, model::Id self,
              bool reuse) {
    if (width != 2 || first % 2 != 0 || on_master(at, first)) return false;
    for (const model::Bus& b : at.edit->buses) {
        if (b.id == self || b.hardware == model::kNoHardwareOut) continue;
        if (reuse && b.hardware == first && b.hardware_width == 2) continue;
        if (shares(first, width, b.hardware, b.hardware_width)) return false;
    }
    return true;
}

}  // namespace

std::string path_guard_document_refusal(const model::Snapshot& doc) {
    const auto& buses = doc.edit->buses;
    for (std::size_t i = 0; i < buses.size(); ++i) {
        const model::Bus& p = buses[i];
        if (p.hardware == model::kNoHardwareOut) continue;
        bool ok = p.hardware_width == 2 && p.hardware % 2 == 0 && !on_master(doc, p.hardware);
        for (std::size_t j = 0; ok && j < i; ++j) {
            const model::Bus& o = buses[j];
            ok = o.hardware == model::kNoHardwareOut ||
                 !shares(p.hardware, p.hardware_width, o.hardware, o.hardware_width);
        }
        if (!ok) return "output path \"" + p.name + "\": " + kPathGuardRefusal;
    }
    return {};
}

std::string path_guard_refusal(const model::Snapshot& at, model::MemberRef member) {
    if (const auto* p = member.get_if<model::SetBusPath>()) {
        if (p->first == model::kNoHardwareOut) return {};
        return playable(at, p->first, p->width, p->bus, false) ? std::string() : kPathGuardRefusal;
    }
    if (const auto* r = member.get_if<model::RouteToHardware>()) {
        if (r->first == model::kNoHardwareOut) return {};
        return playable(at, r->first, r->width, 0, true) ? std::string() : kPathGuardRefusal;
    }
    if (const auto* m = member.get_if<model::SetMonitorBus>()) {
        for (const model::Bus& b : at.edit->buses) {
            if (b.hardware == model::kNoHardwareOut) continue;
            for (const std::uint16_t ch : m->bus.outputs) {
                if (shares(ch, 1, b.hardware, b.hardware_width)) return kPathGuardRefusal;
            }
        }
    }
    return {};
}

}  // namespace sonora
