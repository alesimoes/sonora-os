// SPDX-License-Identifier: GPL-3.0-or-later
//
// The neural Tone Match View and Library (ui/tone_match) as the QVariantMaps
// the window's QML reads. A conversion and nothing else: every decision is in
// the model.
#pragma once

#include <QVariantList>
#include <QVariantMap>
#include <vector>

#include "sonora/ui_tone_match/neural_view.h"
#include "sonora/ui_tone_match/tone_params.h"

namespace sonora::ui {

QVariantMap neural_view_map(const ui_tone_match::NeuralView& v);
QVariantMap library_map(const ui_tone_match::LibraryView& v);

// The Tone tab's cells in the shape InsertParamSection reads (see
// tone_match_sections), and {key: {text, position, step}} with the window's
// own readouts (Off, percent, Full).
QVariantList tone_cells_sections(const std::vector<ui_tone_match::CellSection>& sections);
QVariantMap tone_cells_values(const std::vector<ui_tone_match::CellSection>& sections);

}  // namespace sonora::ui
