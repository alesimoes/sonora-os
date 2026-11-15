// SPDX-License-Identifier: GPL-3.0-or-later
#include "automatch_preference.h"

namespace sonora::ui {

bool AutomatchPreference::push(uint32_t ms) {
    error_.clear();
    std::string bytes;
    if (!api::wire::encode(api::SetAutomatchMs{ms}, bytes, error_)) return false;
    return sender_.send(bytes, error_);
}

bool AutomatchPreference::set_ms(uint32_t ms) {
    if (!push(ms)) return false;
    ms_ = ms;
    return true;
}

bool AutomatchPreference::hello() { return push(ms_); }

}  // namespace sonora::ui
