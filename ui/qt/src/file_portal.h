// SPDX-License-Identifier: GPL-3.0-or-later
//
// Whether the system's own file dialog can open: a desktop portal answering
// on the session bus. Under the kiosk there is none, and Qt would then draw a
// stand-in of its own, so the panel keeps its simple browser instead of
// pretending to be native.
#pragma once

namespace sonora::ui {

// False when `kiosk`, with no session bus, or with no portal on it. Asks the
// bus once per call; the panel calls it when it opens, not per frame.
bool system_file_dialog_available(bool kiosk);

}  // namespace sonora::ui
