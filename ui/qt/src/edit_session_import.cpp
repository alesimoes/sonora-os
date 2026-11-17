// SPDX-License-Identifier: GPL-3.0-or-later
#include "edit_controller.h"

namespace sonora::ui {

bool EditController::apply_import(const model::Compound& ops, std::string& why) {
    return submit(ops, why);
}

}  // namespace sonora::ui
