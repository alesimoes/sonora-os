// SPDX-License-Identifier: GPL-3.0-or-later
//
// One alignment target across audio interfaces (ADR-0289 §3; plan
// drivers.multi_interface S3). The plug-in graph's own compensation stays
// compensate()'s (plan_graph.h); this adds the per-device terms around it:
//
//   path = input(d_in) + domain(d_in) + plugins + output(d_out) + domain(d_out)
//
// Every device's inputs are padded to the slowest input path and every
// device's outputs to the slowest output path, so a click that enters two
// interfaces at the same moment reaches the session on the same frame, and a
// frame the session plays leaves every interface at the same moment. One
// round trip then holds for all of them, and it is the L that
// Session::set_input_latency() takes (ADR-0019): a take on Interface 2 is
// placed exactly as one on Interface 1.
//
// POD with fixed arrays: it rides in the PlaybackPlan (ADR-0009 plan swap),
// so the audio thread reads it with the plan it adopted and never allocates.
#pragma once

#include <cstdint>

namespace sonora {

// contracts/api's kMaxInterfaces and contracts/backend's kMaxDevices: the
// core does not link the wire contract, so the number is repeated here and
// a test holds the three together.
constexpr uint32_t kMaxAlignedDevices = 8;

// What the control thread knows of one open device, in frames at the master
// rate. Channels are the device's span in the session's flat input and
// output lists (Interface 1's first, ADR-0289 §4).
struct DeviceLatency {
    uint32_t input_frames = 0;    // ADR-0019 loopback, or the driver's report
    uint32_t output_frames = 0;
    uint32_t domain_frames = 0;   // 0 on the master; ring + resampler on a follower
    uint32_t first_input = 0;
    uint32_t inputs = 0;
    uint32_t first_output = 0;
    uint32_t outputs = 0;
};

struct DeviceAlignment {
    // 0 or 1: nothing to align; the pad passes the block through untouched.
    uint32_t device_count = 0;
    uint32_t first_input[kMaxAlignedDevices] = {};
    uint32_t input_count[kMaxAlignedDevices] = {};
    uint32_t first_output[kMaxAlignedDevices] = {};
    uint32_t output_count[kMaxAlignedDevices] = {};
    // Frames each device's channels are delayed by, already clamped to the
    // pad's maximum.
    uint32_t input_pad[kMaxAlignedDevices] = {};
    uint32_t output_pad[kMaxAlignedDevices] = {};
    // The slowest input and output paths, domain included.
    uint32_t input_path = 0;
    uint32_t output_path = 0;
    // input_path + output_path: the round trip every device now shares, the
    // session's input latency (record offset compensation).
    uint32_t record_latency = 0;
    // The plug-in graph's compensation (PlaybackPlan::compensation_frames).
    uint32_t plugin_frames = 0;
    // The one target: what every path, from any input to any output, totals.
    uint32_t target_frames = 0;
    // The worst pad left short by the maximum (non-zero is shown red).
    uint32_t shortfall_frames = 0;
};

// Control thread. `count` past kMaxAlignedDevices is cut to it; pads over
// `max_pad_frames` are clamped and reported in shortfall_frames.
DeviceAlignment align_devices(const DeviceLatency* devices, uint32_t count, uint32_t plugin_frames,
                              uint32_t max_pad_frames);

}  // namespace sonora
