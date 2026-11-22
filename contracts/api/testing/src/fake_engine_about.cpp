// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine's about.get (ADR-0343, protocol 112): the scripted AboutInfo
// with Hello's protocol, refused with an argument as the engine refuses it.
#include "sonora/api/fake_engine.h"

#include <string>

#include "sonora/api/about.h"

namespace sonora::api::testing {

AboutInfo fake_about_info() {
    AboutInfo info;
    info.version = "0.0.0+fake";
    info.build_id = "20261122.000000000";
    info.commit_date = "2026-11-22";
    info.channel = kChannelDev;
    info.protocol = kProtocolVersion;
    info.license = "GPL-3.0-or-later";
    return info;
}

bool FakeEngine::about_command(const CommandRequest& r, std::string& text) const {
    if (!r.argument.empty()) {
        text = "about.get takes no argument";
        return false;
    }
    AboutInfo info = cfg_.about;
    info.protocol = hello_.protocol_version;
    text = validate_about_info(info);
    if (!text.empty()) return false;
    text = encode_about_info(info);
    return true;
}

}  // namespace sonora::api::testing
