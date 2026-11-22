// SPDX-License-Identifier: GPL-3.0-or-later
//
// A fitted `.nam` through the shipped kernels (ADR-0324 §2 step 5): the same
// `common/dsp/neural` WaveNet and LSTM the plugin runs, never the trainer's
// framework, so what is scored is what the plugin will play. Offline only:
// it allocates, and it runs on this process's thread.
#pragma once

#include <string>
#include <vector>

#include "sonora/ampcab/nam_file.h"
#include "sonora/analyze/tone_search.h"

namespace sonora::analyze::neural {

// `in` through `model`. The kernels run at the capture's rate: the input is
// resampled to it and the output back, so out lines up with `in` (the
// models have no latency). False with `error` when the kernel refuses the
// model or the audio holds a non-finite sample.
bool run_nam(const sonora::ampcab::NamModel& model, const MonoBuffer& in, MonoBuffer& out, std::string& error);

// Error-to-signal ratio of x against the target y after the best single
// gain on x (the capture's level is not the model's, and level is matched by
// loudness elsewhere): 1 - (x.y)^2 / (|x|^2 |y|^2). 0 is identical, 1 is
// unrelated; 1 when either is silent. Same length required (the shorter
// wins).
double gain_matched_esr(const std::vector<float>& x, const std::vector<float>& y);

}  // namespace sonora::analyze::neural
