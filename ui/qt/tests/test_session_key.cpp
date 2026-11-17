// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session key in the interface (ADR-0247): session.key without a text
// asks, offering the key in force; with one it sets the key and every Sonora
// Tuner's Key and Scale in one operation; "none" clears it and leaves the
// tuners; a text that is not a key is refused with the reason and changes
// nothing.
#include <QGuiApplication>
#include <QSignalSpy>
#include <cstdio>
#include <string>

#include "edit_controller.h"
#include "peak_source.h"
#include "session_model.h"
#include "sonora/model/key_follow.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

constexpr uint32_t kRate = 48000;

float param(const Snapshot& s, Id insert, const char* key) {
    const InsertMix* m = s.mix.find_insert(insert);
    if (m == nullptr) return -1.0f;
    for (const ParamValue& p : m->params) {
        if (p.key == key) return p.value;
    }
    return -1.0f;
}

int test_session_key_command() {
    ModelDocument doc(make_demo_session(2, kRate));
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    CommandRegistry local;
    session.installCommands(local);
    QSignalSpy asked(&session, &SessionModel::sessionKeyRequested);
    std::string why;

    AddInsert tuner;
    tuner.track = doc.snapshot().edit->tracks[0]->id;
    tuner.insert = doc.snapshot().next_id;
    tuner.slot = 0;
    tuner.plugin = PluginRef{PluginFormat::Lv2, kTunerUri, "Sonora Tuner", "1"};
    tuner.params = {{"key", 0.0f}, {"scale", 0.0f}};
    CHECK(doc.submit(Operation{tuner}, why));

    CommandContext none;
    CHECK(local.dispatch("session.key", none, why) == DispatchResult::Ok);
    CHECK(asked.size() == 1 && asked.at(0).at(0).toString() == QStringLiteral("none"));

    CommandContext arg;
    arg.argument = "a min";
    CHECK(local.dispatch("session.key", arg, why) == DispatchResult::Ok);
    CHECK(session_key_text(doc.snapshot().settings.key) == "A minor");
    CHECK(param(doc.snapshot(), tuner.insert, "key") == 9.0f);
    CHECK(param(doc.snapshot(), tuner.insert, "scale") == kTunerScaleMinor);

    // The dialog now offers the key in force.
    CHECK(local.dispatch("session.key", none, why) == DispatchResult::Ok);
    CHECK(asked.size() == 2 && asked.at(1).at(0).toString() == QStringLiteral("A minor"));

    // Not a key: refused with the reason, nothing moves.
    arg.argument = "H dorian";
    why.clear();
    CHECK(local.dispatch("session.key", arg, why) == DispatchResult::Failed);
    CHECK(why.find("is not a key") != std::string::npos);
    CHECK(session_key_text(doc.snapshot().settings.key) == "A minor");

    // The same key again is no change and no refusal.
    arg.argument = "A minor";
    CHECK(local.dispatch("session.key", arg, why) == DispatchResult::Ok);

    // None clears the key; the tuner keeps the values it was given.
    arg.argument = "none";
    CHECK(local.dispatch("session.key", arg, why) == DispatchResult::Ok);
    CHECK(!doc.snapshot().settings.key.set);
    CHECK(param(doc.snapshot(), tuner.insert, "key") == 9.0f);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (test_session_key_command() != 0) return 1;
    std::printf("ui_session_key: passed\n");
    return 0;
}
