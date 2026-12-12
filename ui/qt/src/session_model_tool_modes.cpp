// SPDX-License-Identifier: GPL-3.0-or-later
//
// tool.trim.standard|tce|loop, tool.grab.time|separation|object and
// tool.mode.next (ADR-0376): the sub-modes of the Trim and Grabber tools.
// Each picks its tool as well, as choosing from the button's popup does.
#include "preferences.h"
#include "session_model.h"
#include "session_model_support.h"

namespace sonora::ui {

void SessionModel::rememberToolModes() {
    prefs_.trim_mode = ctl_.trim_mode();
    prefs_.grab_mode = ctl_.grab_mode();
    if (prefs_file_.isEmpty()) return;
    std::string why;
    if (!save_preferences(prefs_file_, prefs_, why)) {
        // The mode is in use now; only the next start would forget it, and the
        // operator is told, as a Preferences choice does.
        emit heldNotice(q("in use now, but not kept for the next start: " + why));
    }
}

void SessionModel::installToolModeCommands(const InstallSimple& simple) {
    using Why = std::string;
    const auto trim = [this](TrimMode m) {
        return [this, m](const CommandContext&, Why&) {
            ctl_.set_tool(Tool::Trim);
            ctl_.set_trim_mode(m);
            rememberToolModes();
            return true;
        };
    };
    const auto grab = [this](GrabMode m) {
        return [this, m](const CommandContext&, Why&) {
            ctl_.set_tool(Tool::Grab);
            ctl_.set_grab_mode(m);
            rememberToolModes();
            return true;
        };
    };
    simple("tool.trim.standard", trim(TrimMode::Standard));
    simple("tool.trim.tce", trim(TrimMode::Tce));
    simple("tool.trim.loop", trim(TrimMode::Loop));
    simple("tool.grab.time", grab(GrabMode::Time));
    simple("tool.grab.separation", grab(GrabMode::Separation));
    simple("tool.grab.object", grab(GrabMode::Object));
    simple("tool.mode.next", [this](const CommandContext&, Why& why) {
        if (!ctl_.next_tool_mode(why)) {
            // Held: the key's owner has looked away from the screen by now.
            emit heldNotice(q(why));
            return false;
        }
        rememberToolModes();
        return true;
    });
}

}  // namespace sonora::ui
