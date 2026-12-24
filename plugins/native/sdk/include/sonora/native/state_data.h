// SPDX-License-Identifier: GPL-3.0-or-later
//
// State that is neither a parameter nor a file: what a processor has learned
// from the signal and must find again when the session is reopened or
// bounced (Tonal Trim's held Match measurement, ADR-0385 amendment 1). It
// travels in the processor's state as one opaque string under "data"
// (state.h); a state without it puts the processor back to having learned
// nothing, as a missing parameter takes its default.
//
// Everything here is for a control thread, while process() may be running:
// the processor hands the data to and from its audio thread without a lock
// or an allocation there.
#pragma once

#include <string>

namespace sonora::native {

class StateData {
public:
    virtual ~StateData() = default;

    // What to save; empty when there is nothing (the key is then left out).
    virtual std::string save_data() const = 0;
    // Restores what save_data() gave; an empty text clears it. On failure
    // nothing changes and `error` says why.
    virtual bool load_data(const std::string& text, std::string& error) = 0;
};

}  // namespace sonora::native
