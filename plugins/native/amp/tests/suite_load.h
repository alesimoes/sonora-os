// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amp suite's load-time checks (suite_load.cpp), run by suite.cpp.
#pragma once

#include <memory>

#include "sonora/measure/measure.h"
#include "sonora/native/amp.h"

namespace sonora::native::suites::amp_load {

// An amp whose load-time CPU bar cannot refuse a capture. The bar is a wall
// clock measurement of this machine, so under load it refused captures the
// checks need loaded; the bar itself is tested deterministically by refusal()
// with an injected budget, and by nothing that depends on how busy the host is.
inline std::unique_ptr<Amp> make_loadable_amp() {
    auto p = make_amp();
    p->set_budget(amp::Budget{1e12, 1e12});
    return p;
}

// Over the class-E budget: refused with a held notice, never loaded.
void refusal(measure::Suite& s);
// The "model" slot: a .nam by path, a bad path, a refused one, cleared.
void file_slot(measure::Suite& s);
// A capture that needs another latency waits for the next prepare().
void deferred(measure::Suite& s);
// Loads from a control thread while the audio thread renders.
void concurrent_loads(measure::Suite& s);

}  // namespace sonora::native::suites::amp_load
