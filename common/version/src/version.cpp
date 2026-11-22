// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/version.h"

#include "sonora_version_generated.h"

namespace sonora::version {

const char* version() { return SONORA_GEN_VERSION; }
const char* build_id() { return SONORA_GEN_BUILD_ID; }
const char* commit_date() { return SONORA_GEN_COMMIT_DATE; }
const char* channel() { return SONORA_GEN_CHANNEL; }

}  // namespace sonora::version
