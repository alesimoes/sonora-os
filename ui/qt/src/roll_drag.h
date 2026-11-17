// SPDX-License-Identifier: GPL-3.0-or-later
//
// The maths of the Option/Alt-drag that sets a pre- or post-roll (ADR-0234):
// left of the press is pre-roll, right is post-roll, one pixel is a fixed
// slice of a second. Kept apart from the QML so a test can drive it. The
// range check stays in the Transport window (setPreRollText/setPostRollText),
// so a drag past 60 s is refused there, loudly, and never clamped silently.
#pragma once

#include <QObject>
#include <QString>

namespace sonora::ui {

class RollDrag : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    // -1 pre-roll (dragged left), +1 post-roll (dragged right), 0 no drag yet.
    Q_INVOKABLE int side(double dx) const;
    // Seconds the drag spans, never negative; 0 for a bad scale.
    Q_INVOKABLE double seconds(double dx, double pixelsPerSecond) const;
    // The text handed to the window: tenths of a second, "" when there is no drag.
    Q_INVOKABLE QString text(double dx, double pixelsPerSecond) const;
};

}  // namespace sonora::ui
