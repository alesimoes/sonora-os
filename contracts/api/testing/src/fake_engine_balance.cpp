// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine's balance analysis (ADR-0419, protocol 135). It measures
// nothing: a test scripts each BalanceSpectra, and the fake sends it only
// while a client has the analysis on, under the generation of its own reset.
#include <string>
#include <utility>

#include "sonora/api/balance_analysis.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/wire.h"

namespace sonora::api::testing {

bool FakeEngine::balance_command(const CommandRequest& r, std::string& why) {
    if (r.command == kCommandBalanceAnalysisReset) {
        if (!r.argument.empty()) {
            why = "balance.analysis.reset takes no argument";
            return false;
        }
        ++balance_generation_;
        return true;
    }
    SetBalanceAnalysis set;
    if (!decode_balance_analysis(r.argument, set, why)) return false;
    balance_on_ = set.enabled;
    return true;
}

bool FakeEngine::script_balance(BalanceSpectra spectra) {
    if (!connected_ || !balance_on_) return false;
    spectra.generation = balance_generation_;
    std::string bytes, error;
    if (!wire::encode(spectra, bytes, error)) return false;
    queue(outbound_, bytes);
    return true;
}

}  // namespace sonora::api::testing
