// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Reference view's live spectra (ADR-0419 §2): a thread of its own, at
// normal priority, drains the balance tap and keeps each slot's average on
// common/spectral_match's grid. Never the audio thread, which only copies,
// nor the control thread, which only reads the averages.
//
// Which blocks count is the tap's to say (a plain roll with no solo); which
// windows count is the gate's: the sum of the sources, or the Master while
// no source is tapped.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "sonora/balance_tap.h"
#include "sonora/spectral_match/band_curve.h"

namespace sonora {

class BalanceAnalyser {
public:
    struct Averages {
        uint32_t generation = 0;   // moves at every reset and table change
        uint32_t table = 0;        // the tap's table the slots belong to
        uint64_t windows = 0;
        uint64_t dropped = 0;      // chunks the ring lost since the reset
        std::vector<spectral_match::Curve> power;   // per slot, the Master first
    };

    // `tap` outlives it.
    BalanceAnalyser(BalanceTap& tap, uint32_t sample_rate);
    ~BalanceAnalyser();
    BalanceAnalyser(const BalanceAnalyser&) = delete;
    BalanceAnalyser& operator=(const BalanceAnalyser&) = delete;

    // The rate fits the grid; false: the averages stay empty.
    bool usable() const { return usable_; }

    // The thread. Control thread only; each a no-op when already so.
    void start();
    void stop();

    // Everything the ring holds, analysed now. The thread's work; a test
    // calls it instead of starting one.
    void drain();
    void reset();
    Averages averages() const;

private:
    void run();
    void restart_locked();

    BalanceTap& tap_;
    const uint32_t sample_rate_;
    std::vector<float> samples_;   // the drainer's

    mutable std::mutex mutex_;     // averager_ and what follows
    spectral_match::CurveAverager averager_;
    bool usable_ = false;
    uint32_t generation_ = 1;
    uint32_t table_ = 0;
    uint32_t used_ = 1;
    uint64_t dropped_base_ = 0;

    std::mutex wake_mutex_;
    std::condition_variable wake_;
    std::atomic<bool> stopping_{false};   // stored under wake_mutex_
    std::thread thread_;
};

}  // namespace sonora
