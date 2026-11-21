// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match Drum DrumView (ui/tone_match) as the QVariantMap the
// window's QML reads. A conversion and nothing else: every decision is in
// the model. The parameter cells of a Shape card reuse tone_match_sections()
// and tone_match_values() of the guitar window.
#pragma once

#include <QVariantMap>

#include "sonora/ui_tone_match/drum_view.h"

namespace sonora::ui {

QVariantMap tone_match_drum_view_map(const ui_tone_match::DrumView& v);

}  // namespace sonora::ui
