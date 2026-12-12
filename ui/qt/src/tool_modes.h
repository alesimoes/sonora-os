// SPDX-License-Identifier: GPL-3.0-or-later
//
// The sub-modes of the Trim and Grabber tools (ADR-0376). Interface state, as
// the edit mode is: they change what a drag does, never the session, so they
// leave no undo step and reach no engine. Qt-free.
#pragma once

namespace sonora::ui {

// Trim: Standard moves an edge (today's behaviour); Tce, "Stretch" to the
// operator, changes the clip's length by an elastic ratio instead of cutting
// it (ADR-0175); Loop repeats the clip as its right edge is dragged out.
enum class TrimMode { Standard, Tce, Loop };
// Grabber: Time moves a clip along the timeline (today's behaviour);
// Separation drags a range inside a clip and separates it on release; Object
// picks several clips, on any tracks, and moves them together.
enum class GrabMode { Time, Separation, Object };

inline const char* trim_mode_name(TrimMode m) {
    switch (m) {
        case TrimMode::Standard: return "Standard";
        case TrimMode::Tce: return "Stretch";
        case TrimMode::Loop: return "Loop";
    }
    return "Standard";
}

inline const char* grab_mode_name(GrabMode m) {
    switch (m) {
        case GrabMode::Time: return "Time";
        case GrabMode::Separation: return "Separate";
        case GrabMode::Object: return "Object";
    }
    return "Time";
}

inline TrimMode step_mode(TrimMode m) {
    return static_cast<TrimMode>((static_cast<int>(m) + 1) % 3);
}
inline GrabMode step_mode(GrabMode m) {
    return static_cast<GrabMode>((static_cast<int>(m) + 1) % 3);
}

// The argument the key router gives tool.trim and tool.grab when a key (not a
// click) sent them: the same tool key pressed again steps the sub-mode, as
// F6 F6 F6 does in Pro Tools. A click on the button never cycles; it opens the
// popup.
inline constexpr const char* kToolKeyArgument = "key";

}  // namespace sonora::ui
