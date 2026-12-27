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

std::vector<PortInfo> by_default(std::vector<PortInfo> ports) {
    for (PortInfo& p : ports) p.system_default = true;
    return ports;
}

// The owner's headphones, picked in the desktop's sound settings, with the
// laptop's own microphone as the input: the card recorded from is not where
// every other program plays.
int test_the_system_output_plays() {
    const std::string phones = "WH-1000XM4";
    const auto laptop = join({device(kHdaOut, 2, false), by_default(device(phones, 2, false))});
    const std::string hda_in = "alsa_input.pci-0000_00_1f.3.analog-stereo";
    CHECK(select_playback(laptop, "", hda_in).front().device == phones);
    CHECK(select_playback(laptop, "", "").front().device == phones);
    // A choice still wins, and one that is away plays where the system does.
    CHECK(select_playback(laptop, kHdaOut, hda_in).front().device == kHdaOut);
    CHECK(select_playback(laptop, "gone", hda_in).front().device == phones);

    // Beside a USB interface the interface plays, unless asked to follow.
    const auto studio = join({device(kUmcOut, 20, true), by_default(device(phones, 2, false))});
    CHECK(select_playback(studio, "", kUmcIn).front().device == kUmcOut);
    CHECK(select_playback(studio, sonora::backend::kFollowSystemOutput, kUmcIn).front().device ==
          phones);

    // A server that names no default: as before.
    const auto unsaid = join({device(kHdaOut, 2, false), device(kUmcOut, 20, true)});
    CHECK(!sonora::backend::has_system_default(unsaid));
    CHECK(select_playback(unsaid, sonora::backend::kFollowSystemOutput, kUmcIn).front().device ==
          kUmcOut);
    return 0;
}

}  // namespace

int main() {
    if (test_card_of() != 0) return 1;
    if (test_the_capture_card_plays() != 0) return 1;
    if (test_the_preference_wins_when_present() != 0) return 1;
    if (test_fallbacks() != 0) return 1;
    if (test_the_system_output_plays() != 0) return 1;
    std::printf("select_playback: all passed\n");
    return 0;
}
