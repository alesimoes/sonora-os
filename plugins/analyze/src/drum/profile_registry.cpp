// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/analyze/drum_profiles.h"
#include "sonora/analyze/instrument_profile.h"

namespace sonora::analyze {

bool instrument_profile(InstrumentClass c, InstrumentProfile& out, std::string& error) {
    switch (c) {
    case InstrumentClass::Guitar: out = guitar_profile(); return true;
    case InstrumentClass::Kick: out = kick_profile(); return true;
    case InstrumentClass::Snare: out = snare_profile(); return true;
    }
    error = "tonematch: unknown instrument class";
    return false;
}

}  // namespace sonora::analyze
