// SPDX-License-Identifier: GPL-3.0-or-later
//
// How many of an engine's outputs count as patched, which is what the caller
// reads to decide whether to connect them again
// (AudioBackend::connected_output_count).
#pragma once

namespace sonora::drivers {

// `to_devices`: outputs linked to a playback device. `linked`: outputs linked
// to anything, a program included. `device_present`: the device this backend
// connected them to is still there.
//
// A program that listens (the phone's listener, a recorder) is no loudspeaker:
// with the headphones gone its links alone would leave the engine silent. They
// stand for a patch only while our device is present and unlinked, which is
// the operator having taken the outputs off it by hand.
constexpr int patched_outputs(int to_devices, int linked, bool device_present) noexcept {
    if (to_devices > 0) return to_devices;
    return device_present ? linked : 0;
}

}  // namespace sonora::drivers
