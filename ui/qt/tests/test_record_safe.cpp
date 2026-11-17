// SPDX-License-Identifier: GPL-3.0-or-later
//
// Record Safe (ADR-0245) in the real QML, on the offscreen platform and a
// recording adapter: Ctrl-click on a track's R toggles the document's flag
// (track.toggle_record_safe, no arm sent, no undo step), the padlock and the
// recessed R follow the replica in the Edit window and on the Mix strip, a
// MIDI track is refused by name, and the engine's refusal to arm a safe
// track is held where the operator looks, not on the status line that clears.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <string>

#include "key_router.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "recording_adapter.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/keymap.h"
#include "timeline_document.h"
#include "transport_model.h"

using namespace sonora;
using namespace sonora::ui;
using model::Frames;
using model::SessionSettings;

namespace {

int failures = 0;

#define OK(cond)                                                                    \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            ++failures;                                                             \
        }                                                                           \
    } while (0)

constexpr Frames kRate = 48000;
const char* const kSafeRefusal = "\"Kick\" is record-safe; take Record Safe off to arm it";

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

void click(QQuickView& view, QQuickItem* item, Qt::KeyboardModifiers mods = Qt::NoModifier) {
    view.grabWindow();
    const QPointF c = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    QTest::mouseClick(&view, Qt::LeftButton, mods, c.toPoint());
}

// The main window over a recording adapter, as the operator sees it.
struct Rig {
    test::RecordingAdapter engine{18, api::testing::FakeEngine::engine_commands()};
    KeyMap map;
    ModelDocument document;
    SyntheticPeakSource peaks{kRate, 120.0};
    SessionModel session{document, peaks, true};
    KeyRouter router;
    TransportModel transport{
        [this]() -> const SessionSettings& { return session.controller().snapshot().settings; },
        [this]() { return session.controller().selection().insertion; }};
    ShellModel model;
    QQuickView view;
    QQuickItem* root = nullptr;

    static KeyMap load(const char* file) {
        KeyMap m;
        std::string err;
        OK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/" + file, m, err));
        return m;
    }

    Rig()
        : map(load("protools.json")),
          document(make_demo_session(4, kRate)),
          router(map, engine.info().implemented_commands,
                 [this](const std::string& c, const CommandContext& ctx) {
                     return engine.send(c, ctx);
                 }),
          model(engine, router) {
        session.installCommands(router.local());
        transport.installCommands(router.local());
        router.prepare(qt_device_chords(true));
        link_transport(model, session, transport);
        view.resize(1280, 720);
        view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                                   {QStringLiteral("session"), QVariant::fromValue(&session)}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        OK(view.status() == QQuickView::Ready);
        if (view.status() != QQuickView::Ready) return;
        root = view.rootObject();
        root->setProperty("transport", QVariant::fromValue(&transport));
        view.show();
        model.tick();
    }

    QQuickItem* item(const QString& name) const { return root ? named(root, name) : nullptr; }
    bool shown(const QString& name) const {
        QQuickItem* i = item(name);
        return i != nullptr && i->isVisible();
    }
    void window(const char* which) {
        session.setWindow(QString::fromLatin1(which));
        QTest::qWait(50);
    }
    std::size_t arms_sent() const {
        std::size_t n = 0;
        for (const auto& s : engine.sent) n += s.command.compare(0, 9, "track.arm") == 0 ||
                                               s.command == "track.toggle_arm";
        return n;
    }
};

void test_ctrl_click_toggles_the_padlock() {
    Rig r;
    if (r.root == nullptr) return;
    r.window("edit");
    QQuickItem* arm = r.item(QStringLiteral("arm0"));
    OK(arm != nullptr && arm->isVisible());
    if (arm == nullptr) return;
    OK(!r.shown(QStringLiteral("editRecordSafe0")) && !arm->property("recessed").toBool());
    OK(r.session.recordSafes().size() == 4 && !r.session.recordSafes()[0]);
    const bool could_undo = r.document.can_undo();

    click(r.view, arm, Qt::ControlModifier);
    r.model.tick();
    OK(r.arms_sent() == 0);
    OK(r.session.recordSafes()[0] && !r.session.recordSafes()[1]);
    OK(r.shown(QStringLiteral("editRecordSafe0")) && arm->property("recessed").toBool());
    OK(r.document.can_undo() == could_undo);

    // The Mix strip's R shows the same padlock.
    r.window("mix");
    OK(r.shown(QStringLiteral("stripRecordSafe0")));
    OK(!r.shown(QStringLiteral("stripRecordSafe1")));
    r.window("edit");

    click(r.view, arm, Qt::ControlModifier);
    r.model.tick();
    OK(!r.session.recordSafes()[0]);
    OK(!r.shown(QStringLiteral("editRecordSafe0")) && !arm->property("recessed").toBool());
    OK(r.arms_sent() == 0);
}

void test_midi_track_is_refused() {
    Rig r;
    if (r.root == nullptr) return;
    model::AddTrack midi;
    midi.track = r.document.snapshot().next_id;
    midi.playlist = midi.track + 1;
    midi.name = "Synth";
    midi.playlist_name = "Synth.01";
    midi.kind = model::TrackKind::Midi;
    midi.channels = 0;
    std::string why;
    OK(r.document.submit(midi, why));
    r.session.documentUpdated();
    OK(!r.session.controller().toggle_record_safe(4, why) &&
       why.find("Synth is a MIDI track") != std::string::npos);
    OK(!r.session.controller().toggle_record_safe(-1, why) && why == "no track is selected");
}

void test_refused_arm_is_held() {
    Rig r;
    if (r.root == nullptr) return;
    r.window("edit");
    QQuickItem* arm = r.item(QStringLiteral("arm0"));
    OK(arm != nullptr);
    if (arm == nullptr) return;
    r.engine.next_result = DispatchResult::Failed;
    r.engine.next_message = kSafeRefusal;
    click(r.view, arm);
    r.engine.next_result = DispatchResult::Ok;
    r.engine.next_message.clear();
    r.model.tick();
    OK(!r.engine.sent.empty() && r.engine.sent.back().command == "track.toggle_arm" &&
       r.engine.sent.back().target == 0);
    OK(r.model.recordRefusal() == QString::fromLatin1(kSafeRefusal));
    OK(r.shown(QStringLiteral("recordRefusal")));
    // Still there after the status line would have cleared.
    for (int i = 0; i < 8; ++i) r.model.tick();
    OK(r.model.recordRefusal() == QString::fromLatin1(kSafeRefusal));
    // Arming another track that may be armed is the operator moving on.
    QQuickItem* other = r.item(QStringLiteral("arm1"));
    OK(other != nullptr);
    if (other == nullptr) return;
    click(r.view, other);
    r.model.tick();
    OK(r.model.recordRefusal().isEmpty());
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    test_ctrl_click_toggles_the_padlock();
    test_midi_track_is_refused();
    test_refused_arm_is_held();
    if (failures != 0) {
        std::fprintf(stderr, "test_ui_record_safe: %d failure(s)\n", failures);
        return 1;
    }
    std::puts("test_ui_record_safe: ok");
    return 0;
}
