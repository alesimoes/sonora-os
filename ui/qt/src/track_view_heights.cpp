// SPDX-License-Identifier: GPL-3.0-or-later
//
// TrackViewModel's heights beyond one row and one preset (ADR-0106): several
// rows at once, "fit" (the selected rows share the track area), a height of
// the row's own from a drag of its lower edge, and what the header asks to
// adapt its content. Interface state like the rest of the model: per machine,
// keyed by session id, never in the session and never an undo step.
#include <algorithm>

#include "track_view_model.h"

namespace sonora::ui {

bool TrackViewModel::setHeights(const std::vector<int>& rows, const std::string& preset, std::string& why) {
    if (preset == "fit") {
        std::vector<int> shown;
        for (const int i : rows) {
            std::string ignored;
            if (valid(i, ignored) && !(view(i).hidden && !armed(i))) shown.push_back(i);
        }
        if (shown.empty()) {
            why = "select the tracks to fit in the window first. No height changed.";
            return false;
        }
        const double scale = src_.base_height && src_.view_height
                                 ? fit_scale(src_.view_height(), src_.base_height(), static_cast<int>(shown.size()))
                                 : 0.0;
        if (!(scale > 0.0)) {
            why = "the Edit window has no track area to fit the tracks in yet. No height changed.";
            return false;
        }
        for (const int i : shown) {
            TrackView v = view(i);
            v.scale = scale;
            v.height = nearest_height(scale);
            write(i, v);
        }
        // The rows that were fitted are the ones in view: the first at the top.
        if (src_.reveal) {
            src_.reveal(shown.front());
            touched();
        }
        return true;
    }
    // One row: its own refusal, word for word.
    if (rows.size() == 1) return setHeight(rows.front(), preset, why);
    int changed = 0;
    std::string first_refusal;
    for (const int i : rows) {
        std::string row_why;
        if (setHeight(i, preset, row_why)) ++changed;
        else if (first_refusal.empty()) first_refusal = row_why;
    }
    // Some rows already at the end of the scale is not a refusal of the rest.
    if (changed == 0) why = first_refusal;
    return changed > 0;
}

bool TrackViewModel::setHeightPx(int index, double px, std::string& why) {
    if (!valid(index, why)) return false;
    const double base = src_.base_height ? src_.base_height() : 0.0;
    if (!(base > 0.0)) {
        why = "the Edit window has no rows to size yet. No height changed.";
        return false;
    }
    TrackView v = view(index);
    const double scale = clamp_row_scale(px / base);
    if (v.scale > 0.0 && std::abs(v.scale - scale) < 1e-6) return true;
    v.scale = scale;
    v.height = nearest_height(scale);
    write(index, v);
    return true;
}

void TrackViewModel::dragHeight(int index, qreal px) {
    std::string ignored;
    setHeightPx(index, px, ignored);
}

bool TrackViewModel::setAllHeightsHeld(const QString& preset) {
    std::vector<int> rows;
    for (int i = 0; i < src_.count(); ++i) rows.push_back(i);
    std::string why;
    const bool ok = setHeights(rows, preset.toStdString(), why);
    if (!ok) hold(why);
    return ok;
}

bool TrackViewModel::setSelectedHeightsHeld(int index, const QString& preset) {
    std::vector<int> rows = src_.selected ? src_.selected() : std::vector<int>{};
    // The row the menu was opened on is always one of them.
    if (std::find(rows.begin(), rows.end(), index) == rows.end()) rows.push_back(index);
    std::string why;
    const bool ok = setHeights(rows, preset.toStdString(), why);
    if (!ok) hold(why);
    return ok;
}

QString TrackViewModel::heightOf(int index) const {
    std::string ignored;
    if (!valid(index, ignored)) return QStringLiteral("medium");
    return QString::fromLatin1(track_height_name(nearest_height(row_scale(view(index)))));
}

}  // namespace sonora::ui
