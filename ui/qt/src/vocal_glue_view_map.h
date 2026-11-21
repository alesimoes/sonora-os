// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Vocal Glue views (ui/vocal_glue) as the QVariantMaps the window's QML
// reads. A conversion and nothing else: every decision is in the models. The
// cell sections are Tone Match's (tone_match_sections); only the value text
// differs, because the Seat parameters carry ms, s, % and ratio units.
#pragma once

#include <QVariantList>
#include <QVariantMap>
#include <vector>

#include "sonora/ui_vocal_glue/vocal_glue_view.h"

namespace sonora::ui {

QVariantMap vocal_glue_seat_map(const ui_vocal_glue::SeatView& v);
QVariantMap vocal_glue_harmony_map(const ui_vocal_glue::HarmonyView& v);

// {key: {text, position, step}} for InsertParamCell.
QVariantMap vocal_glue_values(const std::vector<ui_vocal_glue::CellSection>& sections);

}  // namespace sonora::ui
