// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui_tone_match {

const char* state_name(State s) noexcept {
    switch (s) {
    case State::Empty: return "empty";
    case State::RefInvalid: return "reference_invalid";
    case State::RefTooShort: return "reference_too_short";
    case State::NoRegion: return "no_region";
    case State::RegionSilent: return "region_silent";
    case State::NoDi: return "no_di";
    case State::NoModel: return "no_model";
    case State::Ready: return "ready";
    case State::Analysing: return "analysing";
    case State::Matched: return "matched";
    case State::PartlyMatched: return "partly_matched";
    case State::BudgetReached: return "budget_reached";
    case State::NoCaptures: return "no_captures";
    case State::Cancelled: return "cancelled";
    case State::Interrupted: return "interrupted";
    case State::Error: return "error";
    case State::Edited: return "edited";
    case State::NotEnoughSlots: return "not_enough_slots";
    case State::Applied: return "applied";
    }
    return "empty";
}

const char* tone_word(Tone t) noexcept {
    switch (t) {
    case Tone::Within: return "WITHIN";
    case Tone::Close: return "CLOSE";
    case Tone::Beyond: return "BEYOND";
    case Tone::None: return "";
    }
    return "";
}

}  // namespace sonora::ui_tone_match
