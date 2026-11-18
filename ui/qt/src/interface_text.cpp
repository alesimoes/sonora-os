// SPDX-License-Identifier: GPL-3.0-or-later
#include "interface_text.h"

#include <cstdio>

namespace sonora::ui {

namespace {

std::string fixed(double v, int digits) {
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.*f", digits, v);
    return buf;
}

}  // namespace

std::string interface_name(uint32_t n) { return "Interface " + std::to_string(n); }

const char* interface_state_key(InterfaceState s) {
    switch (s) {
        case InterfaceState::Master: return "master";
        case InterfaceState::Follower: return "follower";
        case InterfaceState::Locked: return "locked";
        case InterfaceState::Locking: return "locking";
        case InterfaceState::Pinned: return "pinned";
        case InterfaceState::Lost: return "lost";
    }
    return "follower";
}

std::string interface_state_text(InterfaceState s) {
    switch (s) {
        case InterfaceState::Master: return "Master";
        case InterfaceState::Follower: return "Follower";
        case InterfaceState::Locked: return "Locked";
        case InterfaceState::Locking: return "Locking";
        case InterfaceState::Pinned: return "Pinned";
        case InterfaceState::Lost: return "Lost";
    }
    return "Follower";
}

InterfaceState resolve_state(const api::InterfaceInfo& info, const api::InterfaceFields* live,
                             bool lost) {
    if (lost) return InterfaceState::Lost;
    if (live != nullptr && live->lock == api::InterfaceLock::Gone) return InterfaceState::Lost;
    if (info.master || (live != nullptr && live->master)) return InterfaceState::Master;
    if (live == nullptr) return InterfaceState::Follower;
    switch (live->lock) {
        case api::InterfaceLock::Locked: return InterfaceState::Locked;
        case api::InterfaceLock::Pinned: return InterfaceState::Pinned;
        case api::InterfaceLock::Locking: return InterfaceState::Locking;
        // Closed: not running yet, so it has not locked to anything.
        default: return InterfaceState::Locking;
    }
}

std::string frames_text(int64_t frames, uint32_t rate) {
    if (rate == 0) return "-";
    return std::to_string(frames) + " frames, " +
           fixed(static_cast<double>(frames) * 1000.0 / rate, 1) + " ms";
}

std::string frames_text(uint32_t frames, uint32_t rate) {
    return frames_text(static_cast<int64_t>(frames), rate);
}

std::string drift_text(int32_t ppb) {
    const double ppm = static_cast<double>(ppb) / 1000.0;
    return (ppb > 0 ? "+" : "") + fixed(ppm, 1) + " ppm";
}

std::string clock_time_text(uint64_t frame, uint32_t rate) {
    if (rate == 0) return "frame " + std::to_string(frame);
    const uint64_t ms = frame * 1000 / rate;
    char buf[48];
    std::snprintf(buf, sizeof buf, "%llu:%02llu:%02llu.%03llu",
                  static_cast<unsigned long long>(ms / 3600000),
                  static_cast<unsigned long long>(ms / 60000 % 60),
                  static_cast<unsigned long long>(ms / 1000 % 60),
                  static_cast<unsigned long long>(ms % 1000));
    return buf;
}

std::string lost_text(const api::InterfaceLoss& loss, uint32_t rate) {
    std::string t = interface_name(loss.display_index) + " lost at " +
                    clock_time_text(loss.frame, rate) + "; the take is kept";
    if (loss.master) t += ", but it was the clock master: the transport stopped";
    return t;
}

std::string arm_hint(const std::vector<api::InterfaceInfo>& interfaces,
                     const std::vector<api::InterfaceFields>& live) {
    for (const api::InterfaceInfo& info : interfaces) {
        if (info.master) continue;
        const api::InterfaceFields* f = nullptr;
        for (const api::InterfaceFields& l : live) {
            if (l.display_index == info.display_index) f = &l;
        }
        if (f == nullptr) continue;   // no live read: nothing to say, nothing invented
        if (f->lock == api::InterfaceLock::Locked || f->lock == api::InterfaceLock::Pinned) continue;
        const std::string which = interface_name(info.display_index);
        if (f->lock == api::InterfaceLock::Gone) return "cannot record: " + which + " is gone";
        return "cannot record: " + which + " is not locked to the clock master yet";
    }
    return {};
}

std::vector<IoRange> io_ranges(const std::vector<api::InterfaceInfo>& interfaces, bool inputs) {
    std::vector<IoRange> out;
    uint32_t at = 0;
    for (const api::InterfaceInfo& i : interfaces) {
        const uint32_t n = inputs ? i.in_channels : i.out_channels;
        out.push_back({i.display_index, at, n});
        at += n;
    }
    return out;
}

uint32_t io_owner(const std::vector<IoRange>& ranges, uint32_t index) {
    for (const IoRange& r : ranges) {
        if (index >= r.first && index - r.first < r.count) return r.display_index;
    }
    return 0;
}

std::string unassigned_label(const api::UnassignedTracks& u, std::size_t place) {
    if (u.display_index != 0) return interface_name(u.display_index);
    return "Missing interface " + std::to_string(place + 1);
}

std::string unassigned_reason(const api::UnassignedTracks& u, std::size_t place) {
    if (u.display_index != 0) {
        return interface_name(u.display_index) + " has fewer channels than the session uses; input is none until it has them";
    }
    return unassigned_label(u, place) + " is not connected; input is none until it returns";
}

}  // namespace sonora::ui
