// SPDX-License-Identifier: GPL-3.0-or-later
//
// select_playback(): which device the outputs play through. Found on the
// owner's UMC1820 under PipeWire: nothing connected the outputs, and the
// capture and playback halves of the card carry different names.
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/playback_device.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using sonora::backend::PortInfo;
using sonora::backend::select_playback;

const std::string kUmcIn = "alsa_input.usb-BEHRINGER_UMC1820_A1-00.multichannel-input";
const std::string kUmcOut = "alsa_output.usb-BEHRINGER_UMC1820_A1-00.multichannel-output";
const std::string kHdaOut = "alsa_output.pci-0000_00_1f.3.analog-stereo";
const std::string kHdmiOut = "alsa_output.pci-0000_01_00.1.hdmi-stereo";

std::vector<PortInfo> device(const std::string& name, uint32_t channels, bool usb) {
    std::vector<PortInfo> ports;
    for (uint32_t c = 0; c < channels; ++c) {
        PortInfo p{name, name + ":playback_AUX" + std::to_string(c), c};
        p.usb = usb;
        ports.push_back(p);
    }
    return ports;
}

std::vector<PortInfo> join(std::vector<std::vector<PortInfo>> parts) {
    std::vector<PortInfo> all;
    for (const auto& p : parts) all.insert(all.end(), p.begin(), p.end());
    return all;
}

int test_card_of() {
    CHECK(sonora::backend::card_of(kUmcIn) == sonora::backend::card_of(kUmcOut));
    CHECK(sonora::backend::card_of(kUmcOut) == "usb-BEHRINGER_UMC1820_A1-00");
    CHECK(sonora::backend::card_of(kHdaOut) != sonora::backend::card_of(kUmcOut));
    CHECK(sonora::backend::card_of("system") == "system");
    return 0;
}

// Onboard listed first, as PipeWire may: the capture card wins, in order.
int test_the_capture_card_plays() {
    const auto all = join({device(kHdaOut, 2, false), device(kUmcOut, 20, true)});
    const auto out = select_playback(all, "", kUmcIn);
    CHECK(out.size() == 20);
    CHECK(out.front().name == kUmcOut + ":playback_AUX0");
    CHECK(out[9].name == kUmcOut + ":playback_AUX9");
    return 0;
}

int test_the_preference_wins_when_present() {
    const auto all = join({device(kHdaOut, 2, false), device(kUmcOut, 20, true)});
    CHECK(select_playback(all, kHdaOut, kUmcIn).front().device == kHdaOut);
    // Absent: the capture card instead of nothing.
    CHECK(select_playback(all, "gone", kUmcIn).front().device == kUmcOut);
    return 0;
}

// No capture device yet, or one with no playback half: the one USB device,
// else the first listed.
int test_fallbacks() {
    const auto all = join({device(kHdaOut, 2, false), device(kUmcOut, 20, true)});
    CHECK(select_playback(all, "", "").front().device == kUmcOut);
    const auto onboard = join({device(kHdmiOut, 2, false), device(kHdaOut, 2, false)});
    CHECK(select_playback(onboard, "", "usb-mic").front().device == kHdmiOut);
    CHECK(select_playback({}, "", kUmcIn).empty());
    return 0;
}

}  // namespace

int main() {
    if (test_card_of() != 0) return 1;
    if (test_the_capture_card_plays() != 0) return 1;
    if (test_the_preference_wins_when_present() != 0) return 1;
    if (test_fallbacks() != 0) return 1;
    std::printf("select_playback: all passed\n");
    return 0;
}
