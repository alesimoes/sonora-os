// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_mix_balance/mix_balance_view.h"

namespace sonora::ui_mix_balance {

const char* state_name(State s) noexcept {
    switch (s) {
    case State::Empty: return "empty";
    case State::Ready: return "ready";
    case State::NoReference: return "no_reference";
    case State::RefInvalid: return "reference_invalid";
    case State::RefTooShort: return "reference_too_short";
    case State::NoRender: return "no_render";
    case State::Analysing: return "analysing";
    case State::Nothing: return "nothing_to_do";
    case State::Balanced: return "balanced";
    case State::Partly: return "partly_balanced";
    case State::LimitStop: return "limit_stop";
    case State::Budget: return "budget_reached";
    case State::Cancelled: return "cancelled";
    case State::Interrupted: return "interrupted";
    case State::Error: return "error";
    case State::Edited: return "edited";
    case State::LoudnessNotHeld: return "loudness_not_held";
    case State::NotEnoughSlots: return "not_enough_slots";
    case State::Applied: return "applied";
    }
    return "empty";
}

const char* scope_name(Scope s) noexcept {
    switch (s) {
    case Scope::All: return "all";
    case Scope::Bus: return "bus";
    case Scope::Tracks: return "tracks";
    case Scope::Levels: return "levels";
    }
    return "all";
}

}  // namespace sonora::ui_mix_balance
