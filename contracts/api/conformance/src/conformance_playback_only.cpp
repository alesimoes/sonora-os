// SPDX-License-Identifier: GPL-3.0-or-later
//
// The conformance check of transport.playback_start and
// transport.playback_stop (ADR-0361 section 3). Its own file so
// conformance.cpp does not grow; it needs only EngineControl.
#include <algorithm>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>

#include "sonora/api/conformance.h"
#include "sonora/api/messages.h"
#include "sonora/api/state_block.h"

namespace sonora::api::conformance {

namespace {

constexpr uint64_t kStepNs = 2'000'000;
constexpr int kMaxSteps = 2500;   // as conformance.cpp's, for a sanitized engine

struct Link {
    Rig& rig;
    EngineControl& e;
    Inbox inbox;

    bool await(uint64_t seq, CommandReply& out) {
        for (int i = 0; i <= kMaxSteps; ++i) {
            e.poll(inbox);
            for (const CommandReply& r : inbox.replies) {
                if (r.seq == seq) {
                    out = r;
                    return true;
                }
            }
            inbox.clear();
            rig.wait_ns(kStepNs);
        }
        return false;
    }
    bool until(const std::function<bool()>& done) {
        for (int i = 0; i <= kMaxSteps; ++i) {
            e.poll(inbox);
            inbox.clear();
            if (done()) return true;
            rig.wait_ns(kStepNs);
        }
        return false;
    }
    bool press(const char* id, CommandReply& r, int32_t target = -1) {
        CommandRequest q;
        q.command = id;
        q.target = target;
        return await(e.send(q), r);
    }
    TransportSnapshot transport() { return e.state().transport(); }
    bool ready() { return (transport().transport_flags & kTransportRecordReady) != 0; }
};

int fail(Rig& rig, const std::string& why) {
    std::fprintf(stderr, "FAIL playback only [%s]: %s\n", rig.name(), why.c_str());
    return 1;
}

}  // namespace

int check_playback_only(Rig& rig) {
    std::unique_ptr<EngineControl> e = rig.make(kProtocolVersion, kStateLayoutVersion);
    std::string error;
    if (!e || !e->connect(error)) return fail(rig, "connect failed: " + error);
    const auto& impl = e->hello().implemented_commands;
    for (const char* id : {"transport.playback_start", "transport.playback_stop"}) {
        if (std::find(impl.begin(), impl.end(), id) == impl.end()) {
            return fail(rig, std::string(id) + " is not announced");
        }
    }
    Link l{rig, *e, {}};
    if (!l.until([&]() { return !l.transport().stale; })) return fail(rig, "state is stale");
    const int32_t take = l.transport().take;
    CommandReply r;

    // Stopped: a plain roll, no take number used; stop ends it.
    if (!l.press("transport.playback_start", r) || r.result != DispatchResult::Ok) {
        return fail(rig, "playback_start failed: " + r.message);
    }
    if (!l.until([&]() { return l.transport().state == TransportState::Rolling; })) {
        return fail(rig, "playback_start did not roll");
    }
    if (!l.press("transport.playback_stop", r) || r.result != DispatchResult::Ok) {
        return fail(rig, "playback_stop failed: " + r.message);
    }
    if (!l.until([&]() { return l.transport().state == TransportState::Stopped; })) {
        return fail(rig, "playback_stop did not stop the roll");
    }
    if (l.transport().take != take) return fail(rig, "a phone roll used a take number");

    // Record-ready: start is refused, stop leaves it ready, nothing records.
    if (!l.press("track.toggle_arm", r, 0) || r.result != DispatchResult::Ok) {
        return fail(rig, "arming failed: " + r.message);
    }
    if (!l.press("transport.record_ready", r) || r.result != DispatchResult::Ok ||
        !l.until([&]() { return l.ready(); })) {
        return fail(rig, "record-ready did not show: " + r.message);
    }
    if (!l.press("transport.playback_start", r) || r.result != DispatchResult::Failed ||
        r.message.empty()) {
        return fail(rig, "playback_start while record-ready was not refused in words");
    }
    if (!l.press("transport.playback_stop", r) || r.result != DispatchResult::Ok) {
        return fail(rig, "playback_stop while record-ready failed: " + r.message);
    }
    if (!l.ready() || l.transport().state != TransportState::Stopped || l.transport().take != take) {
        return fail(rig, "a phone command changed record-ready or started a take");
    }
    if (!l.press("transport.record_ready", r) || r.result != DispatchResult::Ok ||
        !l.until([&]() { return !l.ready(); })) {
        return fail(rig, "record-ready did not go off: " + r.message);
    }

    // Recording: both refused, the take runs on.
    if (!l.press("transport.record", r) || r.result != DispatchResult::Ok ||
        !l.until([&]() { return l.transport().state == TransportState::Recording; })) {
        return fail(rig, "record failed: " + r.message);
    }
    for (const char* id : {"transport.playback_start", "transport.playback_stop"}) {
        if (!l.press(id, r) || r.result != DispatchResult::Failed || r.message.empty()) {
            return fail(rig, std::string(id) + " during a take was not refused in words");
        }
        if (l.transport().state != TransportState::Recording || l.transport().take != take) {
            return fail(rig, std::string(id) + " during a take changed it");
        }
    }
    if (!l.press("transport.stop", r) ||
        !l.until([&]() { return l.transport().state == TransportState::Stopped; })) {
        return fail(rig, "the take did not stop: " + r.message);
    }
    if (!l.press("track.toggle_arm", r, 0) || r.result != DispatchResult::Ok) {
        return fail(rig, "disarming failed: " + r.message);
    }
    std::printf("ok   playback only [%s]\n", rig.name());
    return 0;
}

}  // namespace sonora::api::conformance
