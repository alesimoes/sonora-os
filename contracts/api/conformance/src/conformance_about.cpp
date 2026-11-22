// SPDX-License-Identifier: GPL-3.0-or-later
//
// The conformance check of about.get (ADR-0343, protocol 112). Its own
// file so conformance.cpp does not grow; it needs only EngineControl.
#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>

#include "sonora/api/about.h"
#include "sonora/api/conformance.h"
#include "sonora/api/messages.h"

namespace sonora::api::conformance {

namespace {

constexpr uint64_t kStepNs = 2'000'000;
constexpr int kMaxSteps = 2500;   // as conformance.cpp's, for a sanitized engine

int fail(Rig& rig, const std::string& why) {
    std::fprintf(stderr, "FAIL about.get [%s]: %s\n", rig.name(), why.c_str());
    return 1;
}

bool await(Rig& rig, EngineControl& e, Inbox& inbox, uint64_t seq, CommandReply& out) {
    for (int i = 0; i <= kMaxSteps; ++i) {
        e.poll(inbox);
        for (const CommandReply& r : inbox.replies) {
            if (r.seq == seq) {
                out = r;
                return true;
            }
        }
        rig.wait_ns(kStepNs);
    }
    return false;
}

uint64_t send_about(EngineControl& e, const std::string& argument) {
    CommandRequest r;
    r.command = kCommandAboutGet;
    r.target = -1;
    r.argument = argument;
    return e.send(r);
}

}  // namespace

int check_about(Rig& rig) {
    std::unique_ptr<EngineControl> e = rig.make(kProtocolVersion, kStateLayoutVersion);
    std::string error;
    if (!e || !e->connect(error)) return fail(rig, "connect failed: " + error);
    const auto& caps = e->hello().capabilities;
    if (std::find(caps.begin(), caps.end(), std::string(kCapabilityAbout)) == caps.end()) {
        std::printf("SKIP about.get [%s]: Hello does not announce \"about\"\n", rig.name());
        return 0;
    }
    Inbox inbox;
    CommandReply r;
    if (!await(rig, *e, inbox, send_about(*e, {}), r)) return fail(rig, "no reply");
    if (r.result != DispatchResult::Ok) return fail(rig, "refused: " + r.message);
    AboutInfo info;
    std::string why;
    if (!decode_about_info(r.message, info, why)) return fail(rig, "undecodable: " + why);
    if (info.protocol != e->hello().protocol_version) {
        return fail(rig, "about.info names protocol " + std::to_string(info.protocol) +
                             ", Hello " + std::to_string(e->hello().protocol_version));
    }
    if (!await(rig, *e, inbox, send_about(*e, "x"), r)) return fail(rig, "no reply to an argument");
    if (r.result != DispatchResult::Failed || r.message.empty()) {
        return fail(rig, "an argument was not refused in words");
    }
    std::printf("ok   about.get [%s]\n", rig.name());
    return 0;
}

}  // namespace sonora::api::conformance
