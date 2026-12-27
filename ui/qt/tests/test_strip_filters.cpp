// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip filters (ADR-0371) in the interface, on FakeEngine wired as
// main() wires it: TrackFilterModel's switch, frequency (clamped), slope
// and reset reach the engine's document as SetMix and come back in the
// replica, with no undo step; track.hpf.toggle / track.lpf.toggle act on
// their target; and the real StripFilters.qml: a click on In, a knob drag
// up, and in the narrow form a right-click that opens the popover.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <cstdio>
#include <string>

#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"
#include "track_filter_model.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

constexpr int kTracks = 2;

struct Rig {
    api::testing::FakeEngine fake{config()};
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(kTracks, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    TrackFilterModel filters{session};
    QTemporaryDir dir;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = kTracks;
        return c;
    }

    Rig() {
        session.setSessionsDir(dir.path());
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        session.installCommands(router.local());
        router.prepare({});
    }
    bool connect() {
        std::string error;
        if (!engine.connect(error)) return false;
        settle();
        return doc.synced();
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    model::TrackFilters replica(int t) {
        const model::Snapshot& s = session.controller().snapshot();
        return s.mix.find(s.edit->tracks[static_cast<std::size_t>(t)]->id)->filters;
    }
    model::TrackFilters engine_side(int t) {
        const model::Snapshot& s = fake.document();
        return s.mix.find(s.edit->tracks[static_cast<std::size_t>(t)]->id)->filters;
    }
    QVariantMap row(int t) { return filters.tracks()[t].toMap(); }
};

QQuickItem* find(QQuickItem* it, const QString& name) {
    if (it == nullptr) return nullptr;
    if (it->objectName() == name) return it;
    for (QQuickItem* c : it->childItems())
        if (QQuickItem* hit = find(c, name)) return hit;
    return nullptr;
}

QPoint centre(QQuickItem* item) {
    return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
}

int model_reaches_the_engine() {
    Rig r;
    CHECK(r.connect());
    CHECK(r.row(0)[QStringLiteral("audio")].toBool());
    CHECK(!r.row(0)[QStringLiteral("hpOn")].toBool() && !r.row(0)[QStringLiteral("lpOn")].toBool());
    CHECK(r.row(0)[QStringLiteral("hpText")].toString() == QStringLiteral("80 Hz"));
    CHECK(r.row(0)[QStringLiteral("lpText")].toString() == QStringLiteral("12 kHz"));
    const std::size_t depth = r.session.controller().document().history().undo_depth();

    CHECK(r.filters.toggle(0, true));
    r.settle();
    CHECK(r.replica(0).hp.enabled && r.engine_side(0).hp.enabled);
    CHECK(r.filters.setHz(0, true, 5000.0));   // past the end: clamped
    r.settle();
    CHECK(r.engine_side(0).hp.freq_hz == 2000.0f);
    CHECK(r.filters.setSteep(0, false, true));
    r.settle();
    CHECK(r.engine_side(0).lp.slope_db == 24 && !r.engine_side(0).lp.enabled);
    CHECK(r.filters.resetHz(0, true));
    r.settle();
    CHECK(r.engine_side(0).hp.freq_hz == 80.0f);
    CHECK(r.row(0)[QStringLiteral("hpOn")].toBool() && r.row(0)[QStringLiteral("lpSteep")].toBool());
    CHECK(r.replica(1).is_default());
    // A strip setting, as the fader: no undo step.
    CHECK(r.session.controller().document().history().undo_depth() == depth);

    // The taper: the ends and the middle of each range.
    CHECK(std::fabs(r.filters.hzAt(true, 0.0) - 20.0) < 1e-3);
    CHECK(std::fabs(r.filters.hzAt(false, 1.0) - 20000.0) < 1e-2);
    CHECK(std::fabs(r.filters.hzAt(true, 0.5) - 200.0) < 1e-2);
    CHECK(std::fabs(r.filters.norm(false, r.filters.hzAt(false, 0.3)) - 0.3) < 1e-9);
    CHECK(r.filters.hzText(1250.0) == QStringLiteral("1.25 kHz"));
    std::printf("  model reaches the engine: ok\n");
    return 0;
}

int trim_and_phase_reach_the_engine() {
    Rig r;
    CHECK(r.connect());
    const auto stage = [&r](int t) {
        const model::Snapshot& s = r.fake.document();
        return s.mix.find(s.edit->tracks[static_cast<std::size_t>(t)]->id)->input_stage;
    };
    CHECK(r.row(0)[QStringLiteral("trimText")].toString() == QStringLiteral("0.0 dB"));
    const std::size_t depth = r.session.controller().document().history().undo_depth();
    CHECK(r.filters.setTrim(0, 6.0) && r.filters.togglePolarity(0));
    r.settle();
    CHECK(stage(0).trim_db == 6.0f && stage(0).invert && stage(1).is_default());
    CHECK(r.row(0)[QStringLiteral("trimText")].toString() == QStringLiteral("+6.0 dB"));
    CHECK(r.row(0)[QStringLiteral("inverted")].toBool());
    CHECK(r.filters.setTrim(0, 90.0));   // past the end: clamped
    r.settle();
    CHECK(stage(0).trim_db == model::kTrimMaxDb);
    CHECK(r.session.controller().document().history().undo_depth() == depth);

    CommandContext ctx;
    ctx.target = 1;
    CHECK(r.router.invoke("track.polarity.toggle", ctx).result == DispatchResult::Ok);
    ctx.argument = "-4.5 dB";
    CHECK(r.router.invoke("track.trim", ctx).result == DispatchResult::Ok);
    ctx.argument = "120";
    CHECK(r.router.invoke("track.hpf.set", ctx).result == DispatchResult::Ok);
    r.settle();
    CHECK(stage(1).invert && std::fabs(stage(1).trim_db + 4.5f) < 1e-3f);
    CHECK(r.engine_side(1).hp.enabled && r.engine_side(1).hp.freq_hz == 120.0f);
    ctx.argument = "loud";
    CHECK(r.router.invoke("track.trim", ctx).result != DispatchResult::Ok);
    std::printf("  trim and phase reach the engine: ok\n");
    return 0;
}

int commands_act_on_their_target() {
    Rig r;
    CHECK(r.connect());
    CommandContext ctx;
    ctx.target = 1;
    RouteResult res = r.router.invoke("track.lpf.toggle", ctx);
    CHECK(res.kind == RouteResult::Kind::Local && res.result == DispatchResult::Ok);
    r.settle();
    CHECK(r.engine_side(1).lp.enabled && !r.engine_side(0).lp.enabled);
    res = r.router.invoke("track.hpf.toggle", ctx);
    CHECK(res.result == DispatchResult::Ok);
    r.settle();
    CHECK(r.engine_side(1).hp.enabled);
    // Past the session's tracks: refused, nothing changed.
    ctx.target = 7;
    CHECK(r.router.invoke("track.hpf.toggle", ctx).result != DispatchResult::Ok);
    std::printf("  commands act on their target: ok\n");
    return 0;
}

int the_row_in_qml() {
    Rig r;
    CHECK(r.connect());
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/StripFilters.qml")));
    QObject* made = comp.create();
    if (made == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    auto* row = qobject_cast<QQuickItem*>(made);
    CHECK(row != nullptr);
    QQuickWindow window;
    window.resize(240, 200);
    row->setParentItem(window.contentItem());
    row->setPosition(QPointF(20, 20));
    row->setWidth(120);
    row->setProperty("filters", QVariant::fromValue(static_cast<QObject*>(&r.filters)));
    row->setProperty("track", 0);
    window.show();
    CHECK(QTest::qWaitForWindowExposed(&window));
    CHECK(row->isVisible() && row->implicitHeight() == 52);

    // Wide: In switches the high-pass in.
    QQuickItem* in = find(row, QStringLiteral("stripHpfIn0"));
    CHECK(in != nullptr && in->isVisible());
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centre(in));
    r.settle();
    CHECK(r.engine_side(0).hp.enabled);

    // Over them, the input trim and the phase switch.
    QQuickItem* flip = find(row, QStringLiteral("stripPolarity0"));
    QQuickItem* trim = find(row, QStringLiteral("stripTrim0"));
    CHECK(flip != nullptr && trim != nullptr && flip->isVisible() && trim->isVisible());
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centre(flip));
    const QPoint level = centre(trim);
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, level);
    QTest::mouseMove(&window, level - QPoint(0, 10));
    QTest::mouseMove(&window, level - QPoint(0, 20));
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, level - QPoint(0, 20));
    r.settle();
    CHECK(r.row(0)[QStringLiteral("inverted")].toBool());
    CHECK(r.row(0)[QStringLiteral("trimDb")].toDouble() > 0.0);

    // A drag up raises the frequency; the engine has each step.
    QQuickItem* knob = find(row, QStringLiteral("stripHpfKnob0"));
    CHECK(knob != nullptr);
    const QPoint at = centre(knob);
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, at);
    QTest::mouseMove(&window, at - QPoint(0, 10));
    QTest::mouseMove(&window, at - QPoint(0, 30));
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, at - QPoint(0, 30));
    r.settle();
    CHECK(r.engine_side(0).hp.freq_hz > 80.0f);
    // Alt-click: back to 80 Hz.
    QTest::mouseClick(&window, Qt::LeftButton, Qt::AltModifier, centre(knob));
    r.settle();
    CHECK(r.engine_side(0).hp.freq_hz == 80.0f);

    // Narrow: two switches; a right-click opens the knobs over the strip.
    row->setProperty("narrow", true);
    QQuickItem* lp = find(row, QStringLiteral("stripLpfNarrow0"));
    QQuickItem* pop = find(row, QStringLiteral("stripFiltersPopover0"));
    CHECK(lp != nullptr && pop != nullptr && lp->isVisible() && !pop->isVisible());
    CHECK(!find(row, QStringLiteral("stripHpfIn0"))->isVisible());
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centre(lp));
    r.settle();
    CHECK(r.engine_side(0).lp.enabled);
    QTest::mouseClick(&window, Qt::RightButton, Qt::NoModifier, centre(lp));
    CHECK(pop->isVisible());
    QTest::mouseClick(&window, Qt::RightButton, Qt::NoModifier, centre(lp));
    CHECK(!pop->isVisible());
    delete made;
    std::printf("  the row in QML: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    int failed = 0;
    failed += model_reaches_the_engine();
    failed += trim_and_phase_reach_the_engine();
    failed += commands_act_on_their_target();
    failed += the_row_in_qml();
    if (failed != 0) {
        std::fprintf(stderr, "test_ui_strip_filters: %d failed\n", failed);
        return 1;
    }
    std::printf("test_ui_strip_filters: ok\n");
    return 0;
}
