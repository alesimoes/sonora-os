// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/device_pad.h"

#include <algorithm>

namespace sonora {

DevicePad::DevicePad(uint32_t inputs, uint32_t outputs, uint32_t max_delay, uint32_t max_block)
    : in_channels_(max_delay ? inputs : 0),
      out_channels_(max_delay ? outputs : 0),
      max_delay_(max_delay),
      max_block_(max_block),
      // Each frame is written before it is read, so a delay of max_delay
      // needs one slot more.
      cap_(max_delay + 1),
      history_(new float[static_cast<std::size_t>(in_channels_ + out_channels_) * cap_]()),
      lines_(new Line[in_channels_ + out_channels_]()),
      in_buf_(new float[static_cast<std::size_t>(in_channels_) * max_block_]()),
      in_ptrs_(new const float*[in_channels_ ? in_channels_ : 1]()) {}

void DevicePad::run(uint32_t l, const float* x, float* y, uint32_t frames, uint32_t d) noexcept {
    Line& line = lines_[l];
    float* h = history(l);
    if (!line.warm) {
        // Stale history from before the last single-device stretch would
        // play as a burst: start the line from silence, without a fade.
        std::fill(h, h + cap_, 0.0f);
        line.warm = true;
        line.delay = d;
    }
    const uint32_t old = line.delay;
    uint32_t pos = line.pos;
    for (uint32_t i = 0; i < frames; ++i) {
        h[pos] = x != nullptr ? x[i] : 0.0f;
        const float now = h[pos >= d ? pos - d : pos + cap_ - d];
        if (old != d && i < kFadeFrames) {
            const float was = h[pos >= old ? pos - old : pos + cap_ - old];
            const float g = static_cast<float>(i + 1) / static_cast<float>(kFadeFrames + 1);
            y[i] = was + (now - was) * g;
        } else {
            y[i] = now;
        }
        pos = pos + 1 == cap_ ? 0 : pos + 1;
    }
    line.pos = pos;
    line.delay = d;
}

backend::AudioBlock DevicePad::inputs(const backend::AudioBlock& raw, const DeviceAlignment& a) noexcept {
    // More channels than it was sized for: padding some and not others
    // would misalign the very devices it is meant to align.
    if (a.device_count <= 1 || max_delay_ == 0 || raw.nframes > max_block_ || raw.input_count > in_channels_) {
        if (a.device_count > 1 && max_delay_ != 0) ++unpadded_;
        for (uint32_t l = 0; l < in_channels_; ++l) lines_[l].warm = false;
        return raw;
    }
    const uint32_t count = raw.input_count;
    std::copy(raw.inputs, raw.inputs + count, in_ptrs_.get());
    const uint32_t devices = std::min(a.device_count, kMaxAlignedDevices);
    for (uint32_t dev = 0; dev < devices; ++dev) {
        const uint32_t d = std::min(a.input_pad[dev], max_delay_);
        const uint32_t first = a.first_input[dev];
        const uint32_t end = first + std::min(a.input_count[dev], count > first ? count - first : 0u);
        for (uint32_t c = first; c < end; ++c) {
            float* y = in_buf_.get() + static_cast<std::size_t>(c) * max_block_;
            run(c, raw.inputs[c], y, raw.nframes, d);
            in_ptrs_[c] = y;
        }
    }
    backend::AudioBlock block = raw;
    block.inputs = in_ptrs_.get();
    block.input_count = count;
    return block;
}

void DevicePad::outputs(const backend::AudioBlock& block, const DeviceAlignment& a) noexcept {
    if (a.device_count <= 1 || max_delay_ == 0 || block.nframes > max_block_) {
        for (uint32_t l = in_channels_; l < in_channels_ + out_channels_; ++l) lines_[l].warm = false;
        return;
    }
    const uint32_t count = std::min(block.output_count, out_channels_);
    const uint32_t devices = std::min(a.device_count, kMaxAlignedDevices);
    for (uint32_t dev = 0; dev < devices; ++dev) {
        const uint32_t d = std::min(a.output_pad[dev], max_delay_);
        const uint32_t first = a.first_output[dev];
        const uint32_t end = first + std::min(a.output_count[dev], count > first ? count - first : 0u);
        for (uint32_t c = first; c < end; ++c) {
            if (block.outputs[c] != nullptr) run(in_channels_ + c, block.outputs[c], block.outputs[c], block.nframes, d);
        }
    }
}

}  // namespace sonora
