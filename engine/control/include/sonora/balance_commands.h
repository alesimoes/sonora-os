// SPDX-License-Identifier: GPL-3.0-or-later
//
// The control thread's half of the Reference view (ADR-0419, protocol 135,
// api/balance_analysis.h): balance.analysis.set and .reset, and the
// BalanceSpectra due each turn. The analyser and its thread exist only from
// the first "on". Control thread only.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/api/balance_analysis.h"
#include "sonora/balance_sources.h"
#include "sonora/model/model.h"

namespace sonora {

class BalanceAnalyser;
class BalanceTap;
class CommandRegistry;
class Transport;

class BalanceService {
public:
    // `tap` and `transport` outlive it. `engine_tracks` and `engine_buses`:
    // the session's capacities; with none, only the Master is measured.
    BalanceService(BalanceTap& tap, const Transport& transport, uint32_t sample_rate,
                   uint32_t engine_tracks = 0, uint32_t engine_buses = 0);
    ~BalanceService();

    // False, staying off, with `why`, at a rate the grid does not fit.
    bool set_enabled(bool on, std::string& why);
    void disable();
    bool enabled() const { return enabled_; }
    void reset();

    // The document as it is now: another session or another list of the
    // Master's feeders starts the averages again, a solo in it is said.
    void follow(const model::Snapshot& doc);
    // Once a turn: true, with `out`, when a message is due.
    bool due(uint64_t now_ns, api::BalanceSpectra& out);

private:
    api::BalanceState state() const;
    void follow_sources(const model::Snapshot& doc);

    BalanceTap& tap_;
    const Transport& transport_;
    const uint32_t sample_rate_;
    std::unique_ptr<BalanceAnalyser> analyser_;
    bool enabled_ = false;
    bool soloed_ = false;
    bool sent_ = false;            // since the last "on"
    uint64_t sent_ns_ = 0;
    std::string session_id_;
    const uint32_t engine_tracks_;
    const uint32_t engine_buses_;
    BalanceFeeders feeders_;       // the list last followed
    uint32_t table_ = 0;           // its number at the tap; 0: none yet
    bool unposted_ = false;        // the tap has not taken it yet
};

// `service` outlives the registry's handlers.
void install_balance_commands(CommandRegistry& reg, BalanceService& service);

}  // namespace sonora
