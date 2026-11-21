// SPDX-License-Identifier: GPL-3.0-or-later
#include "features_source.h"

#include <utility>

namespace sonora::ui {

std::uint64_t FeaturesSource::request(Done done) {
    const std::uint64_t seq = send_ ? send_() : 0;
    if (seq == 0) {
        done(false, "the request to the engine was not sent");
        return 0;
    }
    pending_[seq] = std::move(done);
    return seq;
}

bool FeaturesSource::on_reply(const CommandOutcome& reply) {
    const auto it = pending_.find(reply.seq);
    if (it == pending_.end()) return false;
    Done done = std::move(it->second);
    pending_.erase(it);
    if (reply.result == DispatchResult::Ok) {
        done(true, reply.message);
    } else {
        done(false, reply.message.empty() ? dispatch_result_text(reply.result) : reply.message);
    }
    return true;
}

}  // namespace sonora::ui
