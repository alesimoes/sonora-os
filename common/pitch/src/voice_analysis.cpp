// SPDX-License-Identifier: GPL-3.0-or-later
// Stub until slice D2 of ADR-0360 joins pYIN, centre, marks, notes and key.
#include "sonora/pitch/analysis.h"

namespace sonora::pitch {

bool analyse_voice(const std::vector<float>&, uint32_t, const AnalysisConfig&, VoiceAnalysis&,
                   std::string& why) {
    why = "voice analysis is not built yet (ADR-0360 slice D2)";
    return false;
}

}  // namespace sonora::pitch
