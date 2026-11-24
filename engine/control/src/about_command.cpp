// SPDX-License-Identifier: GPL-3.0-or-later
//
// about.get (ADR-0343, protocol 112) on the control thread: the version,
// build and channel this engine process was built as, so the About window
// can show a half-finished update instead of guessing. Its Ok carries the
// about.info text, which the registry's dispatch would clear, so handle()
// gives it here first. Nothing here reaches Session::process().
#include <string>

#include "sonora/api/about.h"
#include "sonora/api/messages.h"
#include "sonora/engine_control_server.h"
#include "sonora/version.h"

namespace sonora {

void EngineControlServer::install_about_command() {
    // In the registry only so Hello lists it; take_about() answers.
    registry_.install(api::kCommandAboutGet,
                      ExplainingHandler([](const CommandContext&, std::string& why) {
                          why = "about.get is answered before the registry";
                          return false;
                      }));
}

bool EngineControlServer::take_about(ClientId from, const api::CommandRequest& r) {
    if (r.command != api::kCommandAboutGet) return false;
    if (!r.argument.empty()) {
        reply(from, r.seq, DispatchResult::Failed, "about.get takes no argument");
        return true;
    }
    api::AboutInfo info;
    info.version = version::version();
    info.build_id = version::build_id();
    info.commit_date = version::commit_date();
    info.channel = version::channel();
    info.protocol = api::kProtocolVersion;
    info.license = version::kLicenseSpdx;
    // The entry layer read it from the image's os-release for the plugin
    // cache (ADR-0012); empty off the image.
    info.image_build_id = opts_.plugin_build_id;
    const std::string why = api::validate_about_info(info);
    if (!why.empty()) {
        reply(from, r.seq, DispatchResult::Failed, "about.get: " + why);
        return true;
    }
    reply(from, r.seq, DispatchResult::Ok, api::encode_about_info(info));
    return true;
}

}  // namespace sonora
