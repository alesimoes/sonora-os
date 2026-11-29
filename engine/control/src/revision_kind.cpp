// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/revision_kind.h"

#include <type_traits>

namespace sonora {

namespace {

// build_plan() reads from the mix only MonitorBus (its outputs and pan law),
// which SetMonitorBus changes and so is not here; fill_track_mix() copies
// TrackMix and SendMix values into a plan that moves tracks, and
// apply_mix() defers to that plan's adoption while one is pending
// (ADR-0023 §4). The four below change TrackMix, SendMix, BusMix and
// VcaMix values only, never the edit state a plan is built from.
template <typename T>
struct MixOnly : std::false_type {};
template <>
struct MixOnly<model::SetMix> : std::true_type {};
template <>
struct MixOnly<model::SetSendMix> : std::true_type {};
template <>
struct MixOnly<model::SetBusMix> : std::true_type {};
template <>
struct MixOnly<model::SetVcaMix> : std::true_type {};

struct IsMixOnly {
    template <typename T>
    bool operator()(const T&) const {
        return MixOnly<T>::value;
    }
};

// What a plan takes from an insert is whether it is active and the chain
// PluginHosting::resolve() binds for its track (plan_builder.cpp reads
// `inserts` for `active` alone, and MixState::inserts not at all). These
// three change InsertMix only: PluginHosting::show() posts a bypass or a
// value to the running chain's store, and a chain's members
// (document_members()) are its inserts and their plug-ins, so none of them
// starts a host.
template <typename T>
struct InsertValue : std::false_type {};
template <>
struct InsertValue<model::SetInsertBypass> : std::true_type {};
template <>
struct InsertValue<model::SetInsertParams> : std::true_type {};
template <>
struct InsertValue<model::SetInsertState> : std::true_type {};

struct KeepsPlan {
    template <typename T>
    bool operator()(const T&) const {
        return MixOnly<T>::value || InsertValue<T>::value;
    }
};

}  // namespace

bool keeps_plan(const model::Member& member) { return member.visit(KeepsPlan{}); }

bool keeps_plan(const model::Operation& op) {
    if (const model::Compound* c = op.get_if<model::Compound>()) {
        if (c->ops.empty()) return false;
        for (const model::Member& m : c->ops) {
            if (!keeps_plan(m)) return false;
        }
        return true;
    }
    return op.visit(KeepsPlan{});
}

bool mix_only(const model::Member& member) { return member.visit(IsMixOnly{}); }

bool mix_only(const model::Operation& op) {
    if (const model::Compound* c = op.get_if<model::Compound>()) {
        if (c->ops.empty()) return false;
        for (const model::Member& m : c->ops) {
            if (!mix_only(m)) return false;
        }
        return true;
    }
    return op.visit(IsMixOnly{});
}

}  // namespace sonora
