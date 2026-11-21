// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// VST3 in render mode (ADR-0305): the offline bounce's host asks for
// kOffline, and a plug-in that refuses it is set up again with kRealtime.
// It is still waited on block by block, so it never misses; only what it
// was told differs, and that is said on stderr, which the engine keeps in
// the bounce's log.

#include "pluginterfaces/vst/ivstaudioprocessor.h"

#include <string>

namespace sonora::plugin_host {

// setupProcessing(setup), and in kOffline the kRealtime retry. True when one
// was accepted; `setup.processMode` is then the mode the plug-in runs in,
// for ProcessData.processMode. Main thread, before setActive.
bool setup_processing(Steinberg::Vst::IAudioProcessor& processor, Steinberg::Vst::ProcessSetup& setup,
                      const std::string& who);

}  // namespace sonora::plugin_host
