// The app's side of paste across sessions (ADR-0142): builds the BringInFn the
// EditController calls when the clipboard holds audio from another session.
#pragma once

#include <functional>
#include <string>

#include "edit_clipboard.h"

namespace sonora::ui {

// `destination_folder` names this session's folder at call time (empty when
// the engine has not said): the files are copied into its Audio Files/. A
// folder that is not known refuses the paste rather than guessing a place.
BringInFn make_paste_bring_in(std::function<std::string()> destination_folder);

}  // namespace sonora::ui
