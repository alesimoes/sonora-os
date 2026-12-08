// SPDX-License-Identifier: GPL-3.0-or-later
//
// ShellModel's reply hook (the Note Pitch panel's Apply answer): a hook fires
// for its command's reply while the shell's own handling still runs, and a
// reply that arrives after the hook's owner is gone calls nothing freed.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickView>
#include <cstdio>
#include <memory>
#include <string>

#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "pitch_panel_hookup.h"
#include "qt_keys.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

constexpr uint32_t kRate = 48000;

int run() {
    api::testing::FakeEngine::Config cfg;
    cfg.tracks = 2;
    api::testing::FakeEngine fake(cfg);
    ControlAdapter engine(fake);
    std::string err;
    CHECK(engine.connect(err));
    KeyMap map;
    CHECK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err));
    ModelDocument doc(make_empty_session(2, kRate));
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    KeyRouter router(map, engine.info().implemented_commands,
                     [&](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     });
    session.installCommands(router.local());
    router.prepare(qt_device_chords(true));
    ShellModel model(engine, router);
    model.tick();

    // A hook sees the reply for its command, the status handling still runs.
    int seen = 0;
    uint64_t seen_seq = 0;
    model.setReplyHook("sample.edit", [&](const CommandOutcome& r) {
        ++seen;
        seen_seq = r.seq;
    });
    CommandContext ctx;
    ctx.argument = "not a sample edit";
    const uint64_t seq = engine.send("sample.edit", ctx);
    const int notices = model.notices().size();
    model.tick();
    CHECK(seen == 1 && seen_seq == seq);
    CHECK(model.notices().size() == notices + 1);  // the shell's held refusal
    model.clearReplyHook("sample.edit");
    engine.send("sample.edit", ctx);
    model.tick();
    CHECK(seen == 1);

    // A panel is asked by command, whatever key the profile binds to it.
    std::string asked;
    model.setPanelCommand([&](const std::string& c) {
        asked = c;
        return true;
    });
    KeyChord chord;
    CHECK(KeyMap::parse_chord("ctrl+a", chord, err));
    model.routeChord(chord);
    CHECK(asked == "edit.select_all");

    // A Commands Keyboard Focus letter is the panel's only with focus on.
    CHECK(KeyMap::parse_chord("z", chord, err));
    asked.clear();
    router.setCommandsFocus(false);
    model.routeChord(chord);
    CHECK(asked.empty());
    router.setCommandsFocus(true);
    model.routeChord(chord);
    CHECK(asked == "edit.undo");
    model.setPanelCommand({});

    // The controller is destroyed before a late reply: nothing is called.
    QQuickView view;
    QQmlComponent comp(view.engine());
    comp.setData("import QtQuick 2.15\nItem {}", QUrl());
    std::unique_ptr<QQuickItem> root(qobject_cast<QQuickItem*>(comp.create()));
    CHECK(root != nullptr);
    auto panel = attach_pitch_panel(root.get(), session, model, router.local());
    CHECK(panel != nullptr);
    engine.send("sample.edit", ctx);
    panel.reset();
    model.tick();
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    register_types();
    return run();
}
