// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/phone/pcm_fanout.h"

#include <cmath>
#include <utility>

namespace sonora::phone {

void append_s16le(const float* interleaved, std::size_t samples, std::string& out) {
    const std::size_t at = out.size();
    out.resize(at + samples * 2);
    for (std::size_t i = 0; i < samples; ++i) {
        float v = interleaved[i];
        if (!(v == v)) v = 0.0f;   // NaN is silence, not a click
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        const long s = std::lround(v * 32767.0f);
        const uint16_t u = static_cast<uint16_t>(static_cast<int16_t>(s));
        out[at + 2 * i] = static_cast<char>(u & 0xff);
        out[at + 2 * i + 1] = static_cast<char>(u >> 8);
    }
}

PcmFanout::PcmFanout(std::size_t max_queued_bytes)
    : max_bytes_(max_queued_bytes), slots_(kMaxListeners) {}

int PcmFanout::add() {
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        if (!slots_[i].used) {
            slots_[i] = Listener{};
            slots_[i].used = true;
            return static_cast<int>(i);
        }
    }
    return -1;
}

void PcmFanout::remove(int id) {
    if (id >= 0 && id < static_cast<int>(slots_.size())) slots_[static_cast<std::size_t>(id)] = Listener{};
}

int PcmFanout::listeners() const {
    int n = 0;
    for (const Listener& l : slots_) n += l.used ? 1 : 0;
    return n;
}

void PcmFanout::push(const std::string& block) {
    for (Listener& l : slots_) {
        if (!l.used) continue;
        l.blocks.push_back(block);
        l.bytes += block.size();
        while (l.bytes > max_bytes_ && l.blocks.size() > 1) {
            l.bytes -= l.blocks.front().size();
            l.blocks.pop_front();
            ++l.dropped;
        }
    }
}

bool PcmFanout::next(int id, std::string& out) {
    if (id < 0 || id >= static_cast<int>(slots_.size())) return false;
    Listener& l = slots_[static_cast<std::size_t>(id)];
    if (!l.used || l.blocks.empty()) return false;
    out = std::move(l.blocks.front());
    l.blocks.pop_front();
    l.bytes -= out.size();
    return true;
}

const PcmFanout::Listener* PcmFanout::find(int id) const {
    if (id < 0 || id >= static_cast<int>(slots_.size())) return nullptr;
    const Listener& l = slots_[static_cast<std::size_t>(id)];
    return l.used ? &l : nullptr;
}

std::size_t PcmFanout::queued_bytes(int id) const {
    const Listener* l = find(id);
    return l ? l->bytes : 0;
}

uint64_t PcmFanout::dropped_blocks(int id) const {
    const Listener* l = find(id);
    return l ? l->dropped : 0;
}

}  // namespace sonora::phone
