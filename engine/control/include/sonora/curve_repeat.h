// SPDX-License-Identifier: GPL-3.0-or-later
//
// When to send a curve again that has not changed. A plug-in without meters
// (AS Cab, AS Amp) publishes its response only when a parameter moves, and a
// client takes a frame older than a second for a plug-in that stopped, so the
// one frame would be drawn for a second and then gone; a client that connects
// later would never have it.
#pragma once

#include <cstdint>
#include <map>

namespace sonora {

class CurveRepeat {
public:
    static constexpr uint64_t kEveryNs = 400'000'000ull;

    // True on the insert's first call and then once every kEveryNs.
    bool due(uint64_t insert, uint64_t now_ns) {
        const auto [it, fresh] = last_.try_emplace(insert, now_ns);
        if (!fresh && now_ns - it->second < kEveryNs) return false;
        it->second = now_ns;
        return true;
    }
    void forget(uint64_t insert) { last_.erase(insert); }

private:
    std::map<uint64_t, uint64_t> last_;
};

}  // namespace sonora
