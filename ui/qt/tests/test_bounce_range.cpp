// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Bounce window's RANGE block (ADR-0302): the plan the choices make
// (bounce_range.h, pure) and the window over FakeEngine's wire: the default
// follows the Edit selection, a refusal is written before OK, the argument
// carries start, end and preroll, and the warm-up is left out for an engine
// that does not announce "mix.bounce.range".
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>
#include <string>
#include <vector>

#include "bounce_range.h"
#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/bounce.h"
#include "sonora/api/bounce_source.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

namespace {

constexpr uint32_t kRate = 48000;
constexpr int kTracks = 3;

sonora::model::SessionSettings settings() {
    sonora::model::SessionSettings s;
    s.sample_rate = kRate;
    return s;
}

BounceRangeInput selection_input(Frames a, Frames b) {
    BounceRangeInput in;
    in.kind = BounceRangeKind::Selection;
    in.selection_start = a;
    in.selection_end = b;
    in.session_end = 480000;
    in.format = TimeFormat::Samples;
    return in;
}

int plan_of_each_choice() {
    const auto s = settings();
    // Whole session, no tail: the argument of a plain bounce (end 0), and the
    // default warm-up of 2 s.
    BounceRangeInput whole;
    whole.session_end = 480000;
    BounceRangePlan p = plan_bounce_range(whole, s);
    CHECK(p.ok && p.start == 0 && p.end == 0 && p.preroll == 96000 && p.stamp.empty());
    CHECK(!p.tail_on && p.length == 480000 && p.label == "whole session");
    // The tail asked for on the whole session is an explicit end.
    whole.tail = 1;
    p = plan_bounce_range(whole, s);
    CHECK(p.ok && p.end == 480000 + 144000 && p.stamp == "00m00s000-00m13s000");

    // Selection 12.3 s to 24.8 s: the tail is on by default and extends the end.
    p = plan_bounce_range(selection_input(590400, 1190400), s);
    CHECK(p.ok && p.start == 590400 && p.end == 1190400 + 144000 && p.preroll == 96000);
    CHECK(p.stamp == "00m12s300-00m27s800" && p.tail_on && p.length == 600000 + 144000);
    CHECK(p.length_text == format_min_sec(744000, kRate));
    CHECK(p.selection_available && !p.loop_available);

    BounceRangeInput in = selection_input(590400, 1190400);
    in.tail = 0;
    in.preroll_text = "0";
    p = plan_bounce_range(in, s);
    CHECK(p.ok && p.end == 1190400 && p.preroll == 0 && p.stamp == "00m12s300-00m24s800");
    in.tail = 1;
    in.tail_text = "1.5";
    p = plan_bounce_range(in, s);
    CHECK(p.ok && p.end == 1190400 + 72000);

    // No selection: refused with the reason, never a silent whole session.
    p = plan_bounce_range(selection_input(0, 0), s);
    CHECK(!p.ok && p.why.find("No selection") != std::string::npos);

    // Loop: greyed with none, a range with one.
    BounceRangeInput loop = selection_input(0, 0);
    loop.kind = BounceRangeKind::Loop;
    p = plan_bounce_range(loop, s);
    CHECK(!p.ok && !p.loop_available);
    loop.loop_start = 48000;
    loop.loop_end = 96000;
    p = plan_bounce_range(loop, s);
    CHECK(p.ok && p.loop_available && p.start == 48000 && p.end == 96000 + 144000);
    return 0;
}

int custom_text_and_refusals() {
    const auto s = settings();
    BounceRangeInput in = selection_input(0, 0);
    in.kind = BounceRangeKind::Custom;
    in.custom_start = "48000";
    in.custom_end = "96000";
    BounceRangePlan p = plan_bounce_range(in, s);
    CHECK(p.ok && p.start == 48000 && p.end == 96000 + 144000);
    in.custom_end = "not a time";
    p = plan_bounce_range(in, s);
    CHECK(!p.ok && p.why.rfind("End:", 0) == 0);
    in.custom_start = "";
    p = plan_bounce_range(in, s);
    CHECK(!p.ok && p.why.rfind("Start:", 0) == 0);
    // An empty range is the engine's own sentence, kept.
    in.custom_start = "96000";
    in.custom_end = "96000";
    p = plan_bounce_range(in, s);
    CHECK(!p.ok && p.why == "There is nothing to bounce: the range is empty.");
    in.custom_end = "48000";
    p = plan_bounce_range(in, s);
    CHECK(!p.ok && p.why == "There is nothing to bounce: the range is empty.");
    // Bars|Beats, the session's own reading.
    in.format = TimeFormat::BarsBeats;
    in.custom_start = "2";
    in.custom_end = "3";
    p = plan_bounce_range(in, s);
    CHECK(p.ok && p.start == frame_of(MusicalTime{2, 1, 0}, s));
    // A warm-up or tail that is not a length is refused as text.
    in = selection_input(48000, 96000);
    in.preroll_text = "-1";
    CHECK(!plan_bounce_range(in, s).ok);
    in.preroll_text = "2";
    in.tail_text = "x";
    p = plan_bounce_range(in, s);
    CHECK(!p.ok && p.why.rfind("Tail length:", 0) == 0);
    in.tail = 0;
    CHECK(plan_bounce_range(in, s).ok);
    return 0;
}

int stamp_is_file_safe() {
    CHECK(bounce_stamp_time(590400, kRate) == "00m12s300");
    CHECK(bounce_stamp_time(0, kRate) == "00m00s000");
    CHECK(bounce_stamp_time(static_cast<Frames>(kRate) * 6000, kRate) == "100m00s000");
    CHECK(bounce_stamp_time(590400, kRate).find(':') == std::string::npos);
    return 0;
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

void press(QQuickItem* win, const char* name) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    if (item != nullptr) QMetaObject::invokeMethod(item, "clicked", Q_ARG(QVariant, QVariant()));
    QCoreApplication::processEvents();
}

void type_into(QQuickItem* win, const char* name, const QString& text) {
    QQuickItem* field = named(win, QString::fromLatin1(name));
    if (field == nullptr) return;
    field->setProperty("text", text);
    QMetaObject::invokeMethod(field, "edited");
    QCoreApplication::processEvents();
}

bool shown(QQuickItem* win, const char* name) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    return item != nullptr && item->isVisible();
}

bool on(QQuickItem* win, const char* name, const char* prop) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    return item != nullptr && item->property(prop).toBool();
}

QString text_of(QQuickItem* win, const char* name) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    return item != nullptr ? item->property("text").toString() : QStringLiteral("<none>");
}

struct Rig {
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(kTracks, kRate)};
    SyntheticPeakSource peaks{kRate, 120.0};
    SessionModel session{doc, peaks, true};
    std::string sent;
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         if (c == "mix.bounce") sent = ctx.argument;
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    QTemporaryDir dir;
    QQuickView view;

    static api::testing::FakeEngine::Config config(bool range) {
        api::testing::FakeEngine::Config c;
        c.tracks = kTracks;
        c.capabilities = {api::kCapabilityBounce, api::kCapabilityBounceSource};
        if (range) c.capabilities.push_back(api::kCapabilityBounceRange);
        return c;
    }
    explicit Rig(bool range) : fake(config(range)) {
        session.setSessionsDir(dir.path());
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        session.installCommands(router.local());
        router.prepare({});
    }
    bool start() {
        std::string error;
        if (!engine.connect(error)) return false;
        for (int i = 0; i < 8; ++i) shell.tick();
        return doc.synced();
    }
    QQuickItem* open() {
        if (view.status() == QQuickView::Null) {
            view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&shell)},
                                       {QStringLiteral("session"), QVariant::fromValue(&session)}});
            view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
            view.resize(1280, 1500);
            view.show();
            if (view.status() != QQuickView::Ready || !QTest::qWaitForWindowExposed(&view)) return nullptr;
        }
        shell.invoke(QStringLiteral("window.bounce"), -1);
        QQuickItem* win = named(view.rootObject(), QStringLiteral("bounceWindow"));
        return win != nullptr && win->isVisible() ? win : nullptr;
    }
    void close() {
        shell.invoke(QStringLiteral("window.bounce"), -1);
        QCoreApplication::processEvents();
    }
    void finish(QQuickItem* win) {
        for (int i = 0; i < 8; ++i) shell.tick();
        press(win, "bounceDismiss");
    }
    api::BounceOptions parsed() {
        api::BounceOptions o;
        std::string why;
        api::parse_bounce_argument(sent, o, why);
        return o;
    }
};

int default_follows_the_selection() {
    Rig r(true);
    CHECK(r.start());
    // No selection: Whole session, the choice greyed and saying why.
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    CHECK(win->property("rangeKind").toString() == QStringLiteral("whole"));
    CHECK(!on(win, "bounceRangeSelection", "available") && !on(win, "bounceRangeLoop", "available"));
    CHECK(text_of(win, "bounceRangeSelection") == QStringLiteral("No selection"));
    CHECK(text_of(win, "bounceTitle").contains(QStringLiteral("whole session")));
    CHECK(shown(win, "bounceWarmUp") && !shown(win, "bounceRangeName"));
    press(win, "bounceStart");
    api::BounceOptions o = r.parsed();
    CHECK(o.start == 0 && o.end == 0 && o.preroll == 96000);
    r.finish(win);
    r.close();

    // A selection of 12.3 s to 24.8 s: the dialog opens on it.
    r.session.controller().select_range(0, 590400, 1190400);
    win = r.open();
    CHECK(win != nullptr);
    CHECK(win->property("rangeKind").toString() == QStringLiteral("selection"));
    CHECK(text_of(win, "bounceTitle").contains(QStringLiteral("selection")));
    CHECK(on(win, "bounceRangeSelection", "active") && on(win, "bounceTail", "active"));
    CHECK(text_of(win, "bounceRangeLength").startsWith(QStringLiteral("File length ")));
    CHECK(text_of(win, "bounceRangeName").contains(QStringLiteral("Bounce 00m12s300-00m27s800")));
    press(win, "bounceStart");
    o = r.parsed();
    CHECK(o.start == 590400 && o.end == 1190400 + 144000 && o.preroll == 96000);
    r.finish(win);

    // Tail off and no warm-up: the range exactly.
    press(win, "bounceTail");
    type_into(win, "bounceWarmUp", QStringLiteral("0"));
    press(win, "bounceStart");
    o = r.parsed();
    CHECK(o.start == 590400 && o.end == 1190400 && o.preroll == 0);
    r.finish(win);

    // A typed name wins over the stamp, which is then not promised.
    named(win, QStringLiteral("bounceName"))->setProperty("text", QStringLiteral("Verse"));
    CHECK(!shown(win, "bounceRangeName"));

    // Per-session state resets when the window opens again.
    press(win, "bounceRangeCustom");
    CHECK(win->property("rangeKind").toString() == QStringLiteral("custom"));
    r.close();
    win = r.open();
    CHECK(win->property("rangeKind").toString() == QStringLiteral("selection"));
    CHECK(win->property("tailChoice").toInt() == -1 && win->property("prerollText").toString() == QStringLiteral("2"));
    return 0;
}

int custom_range_and_its_refusal() {
    Rig r(true);
    CHECK(r.start());
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    press(win, "bounceRangeCustom");
    CHECK(shown(win, "bounceRangeStart") && shown(win, "bounceRangeEnd"));
    // An empty range keeps OK off and says why in the dialog.
    type_into(win, "bounceRangeStart", QStringLiteral("3"));
    type_into(win, "bounceRangeEnd", QStringLiteral("3"));
    CHECK(!on(win, "bounceStart", "available"));
    CHECK(shown(win, "bounceRangeWhy"));
    CHECK(text_of(win, "bounceRangeWhy") == QStringLiteral("There is nothing to bounce: the range is empty."));
    type_into(win, "bounceRangeEnd", QStringLiteral("zz"));
    CHECK(!on(win, "bounceStart", "available") && text_of(win, "bounceRangeWhy").startsWith(QStringLiteral("End:")));
    type_into(win, "bounceRangeEnd", QStringLiteral("5"));
    CHECK(on(win, "bounceStart", "available") && !shown(win, "bounceRangeWhy"));
    const auto& s = r.session.controller().snapshot().settings;
    press(win, "bounceStart");
    const api::BounceOptions o = r.parsed();
    CHECK(o.start == static_cast<uint64_t>(frame_of(MusicalTime{3, 1, 0}, s)));
    CHECK(o.end == static_cast<uint64_t>(frame_of(MusicalTime{5, 1, 0}, s)) + 144000);
    r.finish(win);
    return 0;
}

int without_the_capability() {
    Rig r(false);
    CHECK(r.start());
    r.session.controller().select_range(0, 48000, 96000);
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    // Start, end and tail still work; the warm-up row is gone and not sent.
    CHECK(!shown(win, "bounceWarmUp"));
    CHECK(text_of(win, "bounceRangeHelp").contains(QStringLiteral("no warm-up")));
    press(win, "bounceStart");
    const api::BounceOptions o = r.parsed();
    CHECK(o.start == 48000 && o.end == 96000 + 144000 && o.preroll == 0);
    CHECK(r.sent.find("preroll") == std::string::npos);
    r.finish(win);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (plan_of_each_choice()) return 1;
    if (custom_text_and_refusals()) return 1;
    if (stamp_is_file_safe()) return 1;
    if (default_follows_the_selection()) return 1;
    if (custom_range_and_its_refusal()) return 1;
    if (without_the_capability()) return 1;
    std::printf("ui bounce range: ok\n");
    return 0;
}
