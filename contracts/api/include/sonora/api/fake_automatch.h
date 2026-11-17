// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's half of SetAutomatchMs as a fake (ADR-0007 §7, ADR-0233): it
// takes the message's bytes as the engine's control thread will, and keeps
// the time. Tests and the interface's fake engine use it until the message is
// hooked into wire.h and FakeEngine. Test support, not the audio thread.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "sonora/api/automatch.h"

namespace sonora::api {

class FakeAutomatchStore {
public:
    FakeAutomatchStore() = default;
    // The engine's `--automatch-ms`; out of range falls back to the default,
    // as the engine refuses to start with one and so never holds it.
    explicit FakeAutomatchStore(uint32_t initial_ms)
        : ms_(automatch_ms_in_range(initial_ms) ? initial_ms : kAutomatchDefaultMs) {}

    // True and the time stored, or false with the reason and the old time
    // kept: a refused value never half-applies.
    bool apply(std::string_view bytes, std::string& error) {
        SetAutomatchMs m;
        if (!wire::decode(bytes, m, error)) {
            ++refused_;
            return false;
        }
        ms_ = m.ms;
        ++applied_;
        return true;
    }

    uint32_t ms() const { return ms_; }
    uint32_t applied() const { return applied_; }
    uint32_t refused() const { return refused_; }

private:
    uint32_t ms_ = kAutomatchDefaultMs;
    uint32_t applied_ = 0;
    uint32_t refused_ = 0;
};

}  // namespace sonora::api
