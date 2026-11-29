// SPDX-License-Identifier: GPL-3.0-or-later
//
// The model's way into an applied Tone Match insert (model_slot.h): the
// plugin.file.set is sent once, when the strip shows the insert running, and
// every way it can fail is a held notice that says the insert is there
// without its model. The engine and the strip are scripted.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/ui_tone_match/model_slot.h"

using namespace sonora::ui_tone_match;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

struct Sent {
    uint64_t insert;
    std::string slot, path;
};

struct Rig {
    bool files = true;
    std::vector<Sent> sent;
    std::vector<std::string> held;
    ModelSlotApply apply;
    Rig() {
        ModelSlotApply::Link l;
        l.available = [this] { return files; };
        l.send = [this](uint64_t insert, const std::string& slot, const std::string& path) {
            sent.push_back({insert, slot, path});
            return uint64_t(40 + sent.size());
        };
        l.hold = [this](const std::string& t) { held.push_back(t); };
        apply.set_link(std::move(l));
    }
};

const char* const kPath = "/s/Song/assets/tonematch/abc.nam";

int test_the_set_is_sent_once_when_the_insert_runs() {
    Rig r;
    CHECK(r.apply.begin(7, kPath));
    CHECK(r.apply.state() == ModelSlotApply::State::Waiting && r.apply.pending());
    // The chain is still starting: nothing is sent, nothing is said.
    r.apply.on_slot(true, false, false, "");
    r.apply.on_slot(true, false, false, "");
    CHECK(r.sent.empty() && r.held.empty());
    r.apply.on_slot(true, true, false, "");
    CHECK(r.sent.size() == 1 && r.sent[0].insert == 7 && r.sent[0].slot == "model" && r.sent[0].path == kPath);
    CHECK(r.apply.state() == ModelSlotApply::State::Sent);
    r.apply.on_slot(true, true, false, "");  // the strip is drawn again: not sent twice
    CHECK(r.sent.size() == 1);
    CHECK(!r.apply.on_reply(999, true, ""));  // another command's reply
    CHECK(r.apply.on_reply(41, true, "{}"));
    CHECK(r.apply.state() == ModelSlotApply::State::Loaded && !r.apply.pending() && r.held.empty());
    CHECK(!r.apply.on_reply(41, true, "{}"));  // answered once
    return 0;
}

int test_a_refusal_is_held_in_the_engines_words() {
    Rig r;
    CHECK(r.apply.begin(7, kPath));
    r.apply.on_slot(true, true, false, "");
    CHECK(r.apply.on_reply(41, false, "model not loaded: over the class E budget on this machine"));
    CHECK(r.apply.state() == ModelSlotApply::State::Failed && !r.apply.pending());
    CHECK(r.held.size() == 1);
    CHECK(r.held[0].find("The model was not loaded into Tone Match: model not loaded: over the class E budget") == 0);
    // What is left and what to do: never just "failed".
    CHECK(r.held[0].find("passes the input") != std::string::npos);
    CHECK(r.held[0].find("assets/tonematch") != std::string::npos);
    return 0;
}

int test_a_plugin_that_is_down_fails_the_apply_and_sends_nothing() {
    Rig r;
    CHECK(r.apply.begin(7, kPath));
    r.apply.on_slot(true, false, true, "the plug-in host exited");
    CHECK(r.sent.empty() && r.held.size() == 1);
    CHECK(r.held[0].find("the plug-in is not running: the plug-in host exited.") != std::string::npos);
    CHECK(r.apply.state() == ModelSlotApply::State::Failed);
    r.apply.on_slot(true, true, false, "");  // a later restart does not send behind the notice
    CHECK(r.sent.empty());
    return 0;
}

int test_an_engine_without_plugin_files_and_a_missing_path_are_said_at_once() {
    Rig r;
    r.files = false;
    CHECK(!r.apply.begin(7, kPath));
    CHECK(r.held.size() == 1 && r.held[0].find("plugin.files is not offered") != std::string::npos);
    r.files = true;
    CHECK(!r.apply.begin(7, ""));
    CHECK(r.held.size() == 2 && r.held[1].find("save the session first") != std::string::npos);
    CHECK(!r.apply.begin(0, kPath));
    CHECK(r.sent.empty());
    return 0;
}

int test_an_undone_apply_and_a_new_window_drop_what_was_pending() {
    Rig r;
    CHECK(r.apply.begin(7, kPath));
    r.apply.on_slot(false, false, false, "");  // undone before it ran
    CHECK(r.apply.state() == ModelSlotApply::State::Idle && r.held.empty());
    r.apply.on_slot(true, true, false, "");
    CHECK(r.sent.empty());
    CHECK(r.apply.begin(8, kPath));
    r.apply.on_slot(true, true, false, "");
    r.apply.reset();
    CHECK(!r.apply.on_reply(41, false, "late"));  // a reply for the window that closed is not held
    CHECK(r.held.empty() && r.apply.state() == ModelSlotApply::State::Idle);
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_the_set_is_sent_once_when_the_insert_runs();
    rc |= test_a_refusal_is_held_in_the_engines_words();
    rc |= test_a_plugin_that_is_down_fails_the_apply_and_sends_nothing();
    rc |= test_an_engine_without_plugin_files_and_a_missing_path_are_said_at_once();
    rc |= test_an_undone_apply_and_a_new_window_drop_what_was_pending();
    if (!rc) std::puts("ui_tone_match model slot: ok");
    return rc;
}
