// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/device_alignment.h"

#include <algorithm>

namespace sonora {

namespace {

uint32_t saturating_add(uint32_t a, uint32_t b) {
    const uint64_t s = static_cast<uint64_t>(a) + b;
    return s > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<uint32_t>(s);
}

}  // namespace

DeviceAlignment align_devices(const DeviceLatency* devices, uint32_t count, uint32_t plugin_frames,
                              uint32_t max_pad_frames) {
    DeviceAlignment a;
    a.plugin_frames = plugin_frames;
    if (devices == nullptr) count = 0;
    count = std::min(count, kMaxAlignedDevices);
    a.device_count = count;
    for (uint32_t d = 0; d < count; ++d) {
        const DeviceLatency& dev = devices[d];
        a.first_input[d] = dev.first_input;
        a.input_count[d] = dev.inputs;
        a.first_output[d] = dev.first_output;
        a.output_count[d] = dev.outputs;
        a.input_path = std::max(a.input_path, saturating_add(dev.input_frames, dev.domain_frames));
        a.output_path = std::max(a.output_path, saturating_add(dev.output_frames, dev.domain_frames));
    }
    for (uint32_t d = 0; d < count; ++d) {
        const DeviceLatency& dev = devices[d];
        const uint32_t in_need = a.input_path - saturating_add(dev.input_frames, dev.domain_frames);
        const uint32_t out_need = a.output_path - saturating_add(dev.output_frames, dev.domain_frames);
        a.input_pad[d] = std::min(in_need, max_pad_frames);
        a.output_pad[d] = std::min(out_need, max_pad_frames);
        a.shortfall_frames = std::max({a.shortfall_frames, in_need - a.input_pad[d], out_need - a.output_pad[d]});
    }
    a.record_latency = saturating_add(a.input_path, a.output_path);
    a.target_frames = saturating_add(a.record_latency, plugin_frames);
    return a;
}

}  // namespace sonora
