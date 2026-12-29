// SPDX-License-Identifier: GPL-3.0-or-later
//
// The bundles' amp: make_amp_plugin() with the WAV reader AS Cab uses. A
// library of its own, as cab_file.cpp is, because common/audiofile is not in
// the neutral build.
#include "sonora/native/amp.h"
#include "sonora/native/cab_file.h"

namespace sonora::native {

std::unique_ptr<Amp> make_amp_bundle() {
    std::unique_ptr<Amp> amp = make_amp_plugin();
    amp->set_ir_reader(&read_cab_ir_wav);
    return amp;
}

}  // namespace sonora::native
