// SPDX-License-Identifier: GPL-3.0-or-later
//
// The conformance check of plugin.file.set and plugin.file.get (ADR-0345,
// protocol 113). It needs no insert: every engine, with or without a
// session, must refuse in words what the contract does not take, and leave
// nothing changed. What a real slot loads is the engine's own tests'.
#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>

#include "sonora/api/conformance.h"
#include "sonora/api/messages.h"
#include "sonora/api/plugin_files.h"

namespace sonora::api::conformance {

namespace {

constexpr uint64_t kStepNs = 2'000'000;
constexpr int kMaxSteps = 2500;   // as conformance.cpp's, for a sanitized engine
// No session holds this many inserts: a model id no engine has handed out.
constexpr uint64_t kNoInsert = 0xFFFFFFFFFFFFFFF0ull;

int fail(Rig& rig, const std::string& why) {
    std::fprintf(stderr, "FAIL plugin.files [%s]: %s\n", rig.name(), why.c_str());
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

uint64_t send(EngineControl& e, const char* command, const std::string& argument) {
    CommandRequest r;
    r.command = command;
    r.target = -1;
    r.argument = argument;
    return e.send(r);
}

// Empty when `command` with `argument` was refused in words, else why not.
std::string refused(Rig& rig, EngineControl& e, Inbox& inbox, const char* command,
                    const std::string& argument) {
    CommandReply r;
    if (!await(rig, e, inbox, send(e, command, argument), r)) return "no reply";
    if (r.result != DispatchResult::Failed) return "not refused";
    if (r.message.empty()) return "refused without words";
    return {};
}

}  // namespace

int check_plugin_files(Rig& rig) {
    std::unique_ptr<EngineControl> e = rig.make(kProtocolVersion, kStateLayoutVersion);
    std::string error;
    if (!e || !e->connect(error)) return fail(rig, "connect failed: " + error);
    const auto& caps = e->hello().capabilities;
    if (std::find(caps.begin(), caps.end(), std::string(kCapabilityPluginFiles)) == caps.end()) {
        std::printf("SKIP plugin.files [%s]: Hello does not announce \"plugin.files\"\n",
                    rig.name());
        return 0;
    }
    Inbox inbox;
    const PluginFileSet absent{kNoInsert, "target", "/tmp/x.json"};
    PluginFileSet relative = absent;
    relative.path = "x.json";
    const struct {
        const char* what;
        const char* command;
        std::string argument;
    } cases[] = {
        {"a get without an insert id", kCommandPluginFileGet, ""},
        {"a get of an id that is not a number", kCommandPluginFileGet, "x"},
        {"a get of an insert that is not there", kCommandPluginFileGet, std::to_string(kNoInsert)},
        {"a set that does not decode", kCommandPluginFileSet, "x"},
        {"a set of a relative path", kCommandPluginFileSet, encode_plugin_file_set(relative)},
        {"a set of an insert that is not there", kCommandPluginFileSet, encode_plugin_file_set(absent)},
    };
    for (const auto& c : cases) {
        if (std::string why = refused(rig, *e, inbox, c.command, c.argument); !why.empty()) {
            return fail(rig, std::string(c.what) + ": " + why);
        }
    }
    std::printf("ok   plugin.files [%s]\n", rig.name());
    return 0;
}

}  // namespace sonora::api::conformance
