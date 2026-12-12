// SPDX-License-Identifier: GPL-3.0-or-later
//
// The range-to-track commands (ADR-0368): the selected range moves or is
// copied one track down or up at the same time. A refusal is held as a
// notice: the key was pressed without the mouse, often with eyes elsewhere,
// and a status line that fades would leave the operator guessing.
#include "session_model.h"
#include "session_model_support.h"

namespace sonora::ui {

using namespace model;

void SessionModel::installRangeTransferCommands(CommandRegistry& /*local*/,
                                                const InstallSimple& simple) {
    using Why = std::string;
    const auto install = [this, &simple](const char* id, int rows, bool copy) {
        simple(id, [this, rows, copy](const CommandContext&, Why& why) {
            const bool ok = ctl_.transfer_range(rows, 0, copy, why);
            if (!ok && !why.empty()) emit heldNotice(q(why));
            return ok;
        });
    };
    install("edit.move_range_down", +1, false);
    install("edit.move_range_up", -1, false);
    install("edit.copy_range_down", +1, true);
    install("edit.copy_range_up", -1, true);
}

}  // namespace sonora::ui
