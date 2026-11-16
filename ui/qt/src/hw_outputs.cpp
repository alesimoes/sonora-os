// SPDX-License-Identifier: GPL-3.0-or-later
#include "hw_outputs.h"

namespace sonora::ui {

namespace {

bool has_name(const DeviceOutputs& dev, int channel) {
    return channel >= 0 && static_cast<std::size_t>(channel) < dev.names.size() &&
           !dev.names[static_cast<std::size_t>(channel)].empty();
}

}  // namespace

std::string output_label(const DeviceOutputs& dev, int channel) {
    if (has_name(dev, channel)) return dev.names[static_cast<std::size_t>(channel)];
    return "Out " + std::to_string(channel + 1);
}

std::string path_numbers(int first, int width) {
    return width == 2 ? std::to_string(first + 1) + "-" + std::to_string(first + 2)
                      : std::to_string(first + 1);
}

std::vector<HardwareEntry> hardware_entries(const DeviceOutputs& dev) {
    std::vector<HardwareEntry> out;
    for (int c = 0; c < dev.count; ++c) out.push_back({c, 1, output_label(dev, c)});
    for (int c = 0; c + 2 <= dev.count; c += 2) {
        const bool named = has_name(dev, c) || has_name(dev, c + 1);
        out.push_back({c, 2, named ? output_label(dev, c) + " + " + output_label(dev, c + 1)
                                   : "Out " + path_numbers(c, 2)});
    }
    return out;
}

bool path_missing(const DeviceOutputs& dev, int first, int width) {
    return dev.count > 0 && first + width > dev.count;
}

}  // namespace sonora::ui
