// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Insert panel's remembered layout: its width and the sections folded
// shut (ADR-0304). Split from insert_model.cpp, which is past the size limit.
#include "insert_model.h"

namespace sonora::ui {

void InsertModel::setPanelWidth(int width) {
    const int clamped = clamp_panel_width(width);
    if (clamped == panelWidth()) return;
    settings_->set_width(clamped);
    ++layout_revision_;
    emit layoutChanged();
}

bool InsertModel::sectionCollapsed(const QString& section) const {
    return settings_->collapsed(panel_kind_.toStdString(), section.toStdString());
}

void InsertModel::setSectionCollapsed(const QString& section, bool collapsed) {
    if (sectionCollapsed(section) == collapsed) return;
    settings_->set_collapsed(panel_kind_.toStdString(), section.toStdString(), collapsed);
    ++layout_revision_;
    emit layoutChanged();
}

}  // namespace sonora::ui
