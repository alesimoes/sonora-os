// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match View (ui/tone_match) as the QVariantMap the window's QML
// reads. A conversion and nothing else: every decision is in the model.
#pragma once

#include <QVariantList>
#include <QVariantMap>
#include <vector>

#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui {

QVariantMap tone_match_view_map(const ui_tone_match::View& v);

// One meter and one chain card as the window's rows read them; the drum
// window draws the same rows, so it reuses these.
QVariantMap tone_match_meter_map(const ui_tone_match::MeterView& m);
QVariantMap tone_match_card_map(const ui_tone_match::CardView& c);

// The cells of one chain step in the shape InsertParamSection reads:
// [{name, params: [{key, name, control, origin, defaultPosition, automated,
// choiceStyle, labels}]}].
QVariantList tone_match_sections(const std::vector<ui_tone_match::CellSection>& sections);

// {key: {text, position, step}}, what InsertParamCell reads for its value.
QVariantMap tone_match_values(const std::vector<ui_tone_match::CellSection>& sections);

}  // namespace sonora::ui
