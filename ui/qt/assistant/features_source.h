// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one consumer of the engine's mix.features replies (ADR-0307). The Mix
// Assistant window asks for the session's features before a Claude request,
// and Settings > Assistant asks for a dry run to show what would be sent; the
// shell hands out one reply hook per command, so both go through here and each
// gets its own answer by seq. No Qt: tested without a display.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>

#include "engine_adapter.h"

namespace sonora::ui {

class FeaturesSource {
public:
    // Sends mix.features; the request's seq, or 0 when it was not sent.
    using Send = std::function<std::uint64_t()>;
    // `ok`: the features JSON. Otherwise: why there are none.
    using Done = std::function<void(bool ok, const std::string& text)>;

    explicit FeaturesSource(Send send) : send_(std::move(send)) {}

    // Runs `done` when the engine answers, or at once (with the reason) when
    // the request could not be sent. Returns the seq, 0 when not sent.
    std::uint64_t request(Done done);
    // Drops the answer of `seq`: the caller no longer wants it.
    void forget(std::uint64_t seq) { pending_.erase(seq); }
    // From the shell's reply hook. True when the reply was one of ours.
    bool on_reply(const CommandOutcome& reply);

private:
    Send send_;
    std::map<std::uint64_t, Done> pending_;
};

}  // namespace sonora::ui
