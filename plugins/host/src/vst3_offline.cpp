// SPDX-License-Identifier: GPL-3.0-or-later
#include "vst3_offline.h"

#include <cstdio>

namespace sonora::plugin_host {

namespace V = Steinberg::Vst;

bool setup_processing(V::IAudioProcessor& processor, V::ProcessSetup& setup, const std::string& who) {
    if (processor.setupProcessing(setup) == Steinberg::kResultOk) return true;
    if (setup.processMode != V::kOffline) return false;
    setup.processMode = V::kRealtime;
    if (processor.setupProcessing(setup) != Steinberg::kResultOk) return false;
    std::fprintf(stderr,
                 "sonora-plugin-host: %s refused offline processing; it renders in real-time mode, "
                 "still waited for every block\n",
                 who.c_str());
    return true;
}

}  // namespace sonora::plugin_host
