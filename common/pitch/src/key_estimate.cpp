// SPDX-License-Identifier: GPL-3.0-or-later
// Stub until slice D2 of ADR-0360 lands the key estimate: confidence 0 keeps
// the editor chromatic.
#include "sonora/pitch/analysis.h"

namespace sonora::pitch {

KeyEstimate estimate_key(const std::vector<VoiceNote>&) { return KeyEstimate{}; }

}  // namespace sonora::pitch
