// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device's real outputs as the Out chooser lists them (ADR-0273): one
// mono entry per output and one stereo entry per even pair, by number only
// ("Out 1", "Out 1-2"). The device's own port names (Hello::output_names) stay
// in `names` and are never shown. Nothing past the device's count is listed, greyed or otherwise: a
// control that offers a channel the device lacks lies. Pure, no Qt, so the
// Out button, the Mix strip and the New Tracks dialog share one list.
#pragma once

#include <string>
#include <vector>

namespace sonora::ui {

struct DeviceOutputs {
    int count = 0;                      // 0: the engine has not said
    std::vector<std::string> names;     // count entries, or fewer; "" for none
    // AudioDevices `current`, "" when not known: what labels the inputs of a
    // known interface in New Tracks (channel_names.h).
    std::string device;

    bool operator==(const DeviceOutputs& o) const {
        return count == o.count && names == o.names && device == o.device;
    }
};

struct HardwareEntry {
    int first = 0;     // from 0
    int width = 1;     // 1 mono, 2 stereo
    std::string label;
};

// "Out 1" for output `channel` (from 0).
std::string output_label(const DeviceOutputs& dev, int channel);
// Every mono output, then every even stereo pair that fits.
std::vector<HardwareEntry> hardware_entries(const DeviceOutputs& dev);
// "8", "1-2": the number part of a path, 1-based, for the compact header.
std::string path_numbers(int first, int width);
// Whether a path on (first, width) is not wholly on the device. An unknown
// device (count 0) is not "missing": the engine has not said.
bool path_missing(const DeviceOutputs& dev, int first, int width);

// The notice a missing route carries, on the strip, the header button and
// the tooltip.
inline constexpr const char* kMissingOutputNotice =
    "this output is not on the connected device; the track plays nowhere";

}  // namespace sonora::ui
