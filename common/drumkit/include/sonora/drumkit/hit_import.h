// SPDX-License-Identifier: GPL-3.0-or-later
//
// A kit from hits the user already has as audio files (ADR-0400 section 6):
// no song, no separation, no score. The hit was chosen by ear, so it is kept
// as it is: both channels, no level change, no processing. What may change:
// - a file at another rate is resampled to the kit's;
// - more than kMaxLeadMs before the anchor is cut, with a short fade in;
// - more than one second is cut, with a fade out.
// The report says which of these happened.
//
// Control threads only. In sonora_drumkit_import, apart from the kit itself,
// so the plugin does not link the audio decoders.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/drumkit/kit.h"

namespace sonora::drumkit {

struct HitFile {
    std::string path;
    Drum drum = Drum::Snare;
};

struct HitImportReport {
    std::string path;
    std::uint32_t source_rate = 0;
    std::uint32_t source_channels = 0;
    bool resampled = false;
    double lead_cut_ms = 0.0;  // 0: nothing cut
    double tail_cut_ms = 0.0;
};

// One kit of `files`: one file per drum is a single-hit piece; several of one
// drum are its round robins, in the order given. A mono hit beside a stereo
// one is put on both channels. The kit has passed check_kit().
bool import_hits(const std::string& name, const std::string& source_note, const std::vector<HitFile>& files,
                 DrumKit& kit, std::vector<HitImportReport>& reports, std::string& error);

}  // namespace sonora::drumkit
