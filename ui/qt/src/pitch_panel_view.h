// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Pitch panel draws, pushed from a PitchEditorModel into the
// panel's properties. The panel is a plain view (ui/pitch/qt/PitchPanel.qml):
// the model decides, this copies. Shared by the Edit window's entry and the
// pitch screenshot scenes so the two never show different things.
#pragma once

#include <QQuickItem>

#include "sonora/ui_pitch/pitch_view.h"

namespace sonora::ui {

void show_pitch_model(QQuickItem* panel, const ui_pitch::PitchEditorModel& model,
                      const ui_pitch::PitchViewport& view);

}  // namespace sonora::ui
