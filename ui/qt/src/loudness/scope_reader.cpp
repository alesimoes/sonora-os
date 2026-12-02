// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/scope_reader.h"

#include <algorithm>
#include <utility>

namespace sonora::ui {

void ScopeReader::poll(bool alive) {
    fresh_ = 0;
    lost_ = 0;
    changed_ = false;
    ScopeCopy next;
    if (!alive || !fetch_ || !fetch_(next)) {
        stale_ = true;
        idle_ = kStaleTicks;
        return;
    }
    const bool switched =
        have_ && (next.generation != copy_.generation || next.write_count < copy_.write_count);
    uint64_t delta = 0;
    if (switched) {
        // Whatever the ring still holds of the old source is not drawn: the
        // next tick counts from here.
        changed_ = true;
    } else if (!have_) {
        delta = next.write_count;
        fresh_ = static_cast<std::size_t>(std::min<uint64_t>(delta, next.pairs.size()));
    } else {
        delta = next.write_count - copy_.write_count;
        fresh_ = static_cast<std::size_t>(std::min<uint64_t>(delta, next.pairs.size()));
        lost_ = delta - fresh_;
    }
    idle_ = (delta == 0 && !switched) ? std::min(idle_ + 1, kStaleTicks) : 0;
    stale_ = idle_ >= kStaleTicks;
    copy_ = std::move(next);
    have_ = true;
}

}  // namespace sonora::ui
