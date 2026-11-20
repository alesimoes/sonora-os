// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit timeline's horizontal view as the scroll bar and the middle-button
// pan see it (ADR-0300).
#include <algorithm>

#include "session_model.h"

namespace sonora::ui {

qreal SessionModel::viewContentFrames() const {
    // The 5 % tail is what zoom-to-fit leaves; never less than what is shown,
    // so recording past the end keeps a thumb that means something.
    const qreal end = static_cast<qreal>(ctl_.session_end()) * 1.05;
    return std::max(end, viewStartFrames() + viewSpanFrames());
}

void SessionModel::scrollToFrame(qreal frame) {
    ctl_.scroll_to_frame(frame);
    sync();
}

void SessionModel::panBy(qreal dxPx, qreal dyPx) {
    ctl_.scroll_by(dxPx, dyPx);
    sync();
}

}  // namespace sonora::ui
