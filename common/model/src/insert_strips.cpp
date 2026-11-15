// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/insert_strips.h"

namespace sonora::model {

namespace {

bool find_in(const std::vector<Insert>& list, Id insert, std::size_t& index) {
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].id == insert) {
            index = i;
            return true;
        }
    }
    return false;
}

}  // namespace

bool find_strip_insert(const EditState& e, Id insert, StripInsertAt& at) {
    for (std::size_t t = 0; t < e.tracks.size(); ++t) {
        if (find_in(e.tracks[t]->inserts, insert, at.index)) {
            at.kind = StripKind::Track;
            at.strip = t;
            return true;
        }
    }
    for (std::size_t b = 0; b < e.buses.size(); ++b) {
        if (find_in(e.buses[b].inserts, insert, at.index)) {
            at.kind = StripKind::Bus;
            at.strip = b;
            return true;
        }
    }
    if (find_in(e.master_inserts, insert, at.index)) {
        at.kind = StripKind::Master;
        at.strip = 0;
        return true;
    }
    return false;
}

Id strip_slot_insert(const EditState& e, std::size_t index, std::uint8_t slot) {
    const std::vector<Insert>* list = nullptr;
    if (index < e.tracks.size()) {
        list = &e.tracks[index]->inserts;
    } else if (index - e.tracks.size() < e.buses.size()) {
        list = &e.buses[index - e.tracks.size()].inserts;
    } else if (index == e.tracks.size() + e.buses.size()) {
        list = &e.master_inserts;
    }
    if (list == nullptr) return 0;
    for (const Insert& in : *list) {
        if (in.slot == slot) return in.id;
    }
    return 0;
}

bool locate_strip_slot(const EditState& e, Id insert, std::size_t& index, std::uint8_t& slot) {
    StripInsertAt at;
    if (!find_strip_insert(e, insert, at)) return false;
    switch (at.kind) {
        case StripKind::Track: index = at.strip; break;
        case StripKind::Bus: index = e.tracks.size() + at.strip; break;
        case StripKind::Master: index = e.tracks.size() + e.buses.size(); break;
    }
    slot = strip_inserts(e, at)[at.index].slot;
    return true;
}

const std::vector<Insert>& strip_inserts(const EditState& e, const StripInsertAt& at) {
    switch (at.kind) {
        case StripKind::Track: return e.tracks[at.strip]->inserts;
        case StripKind::Bus: return e.buses[at.strip].inserts;
        case StripKind::Master: break;
    }
    return e.master_inserts;
}

Id strip_op_id(const EditState& e, const StripInsertAt& at) {
    switch (at.kind) {
        case StripKind::Track: return e.tracks[at.strip]->id;
        case StripKind::Bus: return e.buses[at.strip].id;
        case StripKind::Master: break;
    }
    return kMasterOutput;
}

std::shared_ptr<const TrackEdit> bus_chain_track(const Bus& bus) {
    auto t = std::make_shared<TrackEdit>();
    t->id = bus.id;
    t->name = bus.name;
    t->channels = 2;
    t->inserts = bus.inserts;
    return t;
}

std::shared_ptr<const TrackEdit> master_chain_track(const EditState& e) {
    auto t = std::make_shared<TrackEdit>();
    t->id = kMasterChain;
    t->name = "Master";
    t->channels = 2;
    t->inserts = e.master_inserts;
    return t;
}

std::vector<std::shared_ptr<const TrackEdit>> insert_chain_strips(const EditState& e) {
    std::vector<std::shared_ptr<const TrackEdit>> out;
    for (const auto& t : e.tracks) {
        if (!t->inserts.empty()) out.push_back(t);
    }
    for (const Bus& b : e.buses) {
        if (!b.inserts.empty()) out.push_back(bus_chain_track(b));
    }
    if (!e.master_inserts.empty()) out.push_back(master_chain_track(e));
    return out;
}

}  // namespace sonora::model
