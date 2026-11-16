// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// libptformat can list a crossfade as a clip from an unrelated track (kick
// clips on a bass track), always on the start sample of one of the track's
// real clips. Pro Tools never stores two clips at one start, so where a track
// has that, a clip whose source family belongs to another track and to none
// of this track's undisputed clips is the decoder's artefact. This works on
// the decoded document only; it reads nothing from the file.

#include <string>

#include "sonora/interchange/ptx_document.h"

namespace sonora::interchange {

// A source's family: its name up to the first '_', '.', '-' or space,
// lower-cased ("BMB.dup1_07.wav" -> "bmb").
std::string ptx_source_family(const std::string& source_name);

// Where clips share a start sample on a track, ranks each by its source
// family: 2 when the track's own name has that family, 1 when the family has
// an undisputed clip (a start of its own) on the track, 0 otherwise. A clip
// ranked below another at its start goes when its family is claimed by
// another track (by its name or an undisputed clip there); equal ranks all
// stay, so a start never loses every clip. The same misread also lands on
// the far side of a join: a clip starting where a clip of the track's name
// family ends goes when its family is claimed elsewhere and has no other
// clip with a start of its own on the track. Each removal is listed in doc.unsupported, one line per
// track. Run before stereo pairing.
void drop_decoder_artefacts(PtxDocument& doc);

}  // namespace sonora::interchange
