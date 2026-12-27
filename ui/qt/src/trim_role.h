// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which of a plug-in's roles a track's name suggests (plan
// native-finishers-v2, section 1.1): the generic instrument words, English and
// Portuguese, of plugins/native/finisher/data/roles_default.json. It is only
// ever offered to the operator, never applied: a name no word matches, or that
// words of two roles match, suggests nothing. No Qt.
#pragma once

#include <string>
#include <vector>

namespace sonora::ui {

// The place in `labels` ("None", "Guitar", ...) or -1.
int trim_role_for(const std::string& track_name, const std::vector<std::string>& labels);

}  // namespace sonora::ui
