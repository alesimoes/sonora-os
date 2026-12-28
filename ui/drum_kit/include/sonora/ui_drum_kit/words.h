// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Drum Kit Maker's sentences in English and Portuguese
// (docs/design/drum-trigger.md section 3). One table, so the models and the
// window never write their own.
#pragma once

#include <string>

#include "sonora/drumkit/hit_doc.h"

namespace sonora::ui_drum_kit {

struct Words {
    const char *title, *close, *tab_files, *tab_song, *tab_kits;
    // By drumkit::Drum: its name, the button that adds a hit to it, and the
    // source that holds only it.
    const char *drum[drumkit::kDrumCount], *add[drumkit::kDrumCount], *only[drumkit::kDrumCount];
    const char *remove, *play, *stop;
    const char *name, *save, *save_load, *replace, *load, *erase, *confirm_erase;
    const char *files_hint, *files_empty, *kits_empty, *up;
    const char *choose_file, *source_none, *from, *to, *whole, *analyze, *analyzing;
    const char *kind_mix, *kind_drums;
    const char *song_caution, *accept, *reject, *reset, *in_song, *use_this;
    const char *mode_single, *mode_composite, *mode_set, *mode_none, *undo;
    const char *good, *usable, *poor;
    const char *rights;
    // Notices.
    const char *no_name, *no_hits, *saved, *loaded, *no_target, *recording, *no_preview;
    const char *unsaved_close, *not_found, *busy, *no_files_engine, *deleted;
};

const Words& words(bool portuguese);

std::string verdict_text(const Words& w, drumkit::Verdict v);
std::string reason_text(bool portuguese, const drumkit::Reason& r);

}  // namespace sonora::ui_drum_kit
