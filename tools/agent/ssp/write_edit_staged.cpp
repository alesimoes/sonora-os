// SPDX-License-Identifier: GPL-3.0-or-later
#include "write_edit_staged.h"

#include <sonora/model/session_file.h>

#include "refusal.h"

namespace sonora::agent::ssp {

bool StagedIdSource::next_id(model::Id& out, ToolResult& refusal) {
    std::string bytes;
    if (!session_.read(bytes, refusal)) return false;
    model::Loaded loaded;
    model::LoadError error;
    if (!model::deserialize(bytes, loaded, error)) {
        refusal = ToolResult{};
        refusal.is_error = true;
        refusal.word = kWordEngineLost;
        refusal.message = "the staged copy does not parse: " + error.text();
        return false;
    }
    out = loaded.snapshot.next_id;
    return true;
}

}  // namespace sonora::agent::ssp
