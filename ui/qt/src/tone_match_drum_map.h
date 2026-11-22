// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match Drum View (ui/tone_match) as the QVariantMap the window's
// QML reads. A conversion and nothing else: every decision is in DrumModel.
#pragma once

#include <QVariantMap>

#include "sonora/ui_tone_match/drum_view.h"

namespace sonora::ui {

QVariantMap drum_view_map(const ui_tone_match::DrumView& v);

}  // namespace sonora::ui
