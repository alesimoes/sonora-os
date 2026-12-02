// SPDX-License-Identifier: GPL-3.0-or-later
//
// Phase 2, who is in the kit by metadata (design 18.1). Bleed makes a
// keyboard or a guitar amp's mic hit like a snare to the timbre test, so
// the proposed kit is decided from what the operator wrote: the track's own
// name and the names of the groups it belongs to, in English and Portuguese.
// The audio only gives the role inside the kit.
//
// Rule (owner's session, 2026-12-02):
//  - a name that holds an other-instrument word (teclado, keys, piano,
//    synth, guit, gtr, baixo, bass, voz, vox, vocal, guia, click, mix...)
//    is never proposed, whatever its group or its audio;
//  - otherwise a name with a drum word (kick, bd, bumbo, bmb, snare, sn,
//    caixa, cx, hat, hh, chimbal, ch, tom, t1..t9, floor, surdo, oh, overs,
//    overhead, room, amb, ride, crash, prato...) is proposed;
//  - otherwise a track in a group whose name is a drum word (bateria,
//    batera, bat, drums, kit) and holds no other-instrument word is proposed;
//  - a neutral name in an other-instrument group ("Audio 5" in "Guitarras")
//    counts as that instrument.
// A drum's printed return ("CXVerb": the snare's reverb) is proposed: its
// hits are the snare's at the snare's time, so leaving it out of the kit's
// cut would leave a flam of the old timing under the moved snare.
// Percussion ("perc", shaker, pandeiro, conga...) counts as an other
// instrument: it is not the kit's mics and never ticked, even in a drum group.
// Words are tokens: split on anything not a letter or digit and at case
// changes ("CXVerb" = CX + Verb, "BaixoL" = Baixo + L), accents folded,
// case ignored, so "CH" never matches inside "Chorus".
#pragma once

#include <string>
#include <vector>

namespace sonora::analyze::synctracks::phase2 {

enum class NameKind { neutral, drum, other };

// The lowercase, accent-folded words of a name.
std::vector<std::string> name_tokens(const std::string& name);

// What one name (a track's or a group's) says: other wins over drum.
NameKind name_kind(const std::string& name);

// What the metadata says about a track: its own name first, then its groups.
NameKind track_kind(const std::string& name, const std::vector<std::string>& groups);

}  // namespace sonora::analyze::synctracks::phase2
