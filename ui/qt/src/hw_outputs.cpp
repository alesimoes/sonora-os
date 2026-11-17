// SPDX-License-Identifier: GPL-3.0-or-later
#include "hw_outputs.h"

namespace sonora::ui {

std::string output_label(const DeviceOutputs&, int channel) {
    // Numbers only: a device's port names ("playback_AUX0") mean nothing to
    // the engineer, and nothing auto-fills from the device.
    return "Out " + std::to_string(channel + 1);
}

std::string path_numbers(int first, int width) {
    return width == 2 ? std::to_string(first + 1) + "-" + std::to_string(first + 2)
                      : std::to_string(first + 1);
}

std::vector<HardwareEntry> hardware_entries(const DeviceOutputs& dev) {
    std::vector<HardwareEntry> out;
    for (int c = 0; c < dev.count; ++c) out.push_back({c, 1, output_label(dev, c)});
    for (int c = 0; c + 2 <= dev.count; c += 2) out.push_back({c, 2, "Out " + path_numbers(c, 2)});
    return out;
}

bool path_missing(const DeviceOutputs& dev, int first, int width) {
    return dev.count > 0 && first + width > dev.count;
}

}  // namespace sonora::ui
