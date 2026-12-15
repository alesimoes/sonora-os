// SPDX-License-Identifier: GPL-3.0-or-later
//
// The sub oscillator: a sine, never a divided square, so the octave below is
// pure and its 3f/2 product does not land in the band. Frequency follows the
// tracker through a 5 ms one-pole (no FM click on a note change); phase is
// pulled onto the tracker's crossings by spreading the error over one period
// (a hard reset would click).
#pragma once

#include "sonora/rt.h"

namespace sonora::native {

class SubOsc {
public:
    void prepare(double sample_rate) noexcept;
    void reset() noexcept;
    // Called on a phase-lock crossing `age` samples old; period in samples.
    void lock_to(double age, double period) noexcept SONORA_RT;
    double tick() noexcept SONORA_RT;

private:
    double a_ = 0.0, phase_ = 0.0, inc_ = 0.0, target_ = 0.0;
    double corr_step_ = 0.0;
    int corr_left_ = 0;
    bool running_ = false;
};

}  // namespace sonora::native
