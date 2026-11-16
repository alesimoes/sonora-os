// SPDX-License-Identifier: GPL-3.0-or-later
//
// The New Tracks dialog's rows, combination by combination, in the real QML
// with the shared InputPicker (ADR-0262): count x Mono/Stereo x Audio/Aux
// Input x input (auto or picked) x output (device, bus, Main) x name, each
// made and read back from the model; the picker opens from the Input column
// and its pick lands in the created track's input; what cannot be made says
// why inline and makes nothing; Tab, Return, Esc, + and - drive it.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <string>
#include <vector>

#include "hw_outputs.h"
#include "io_setup_model.h"
#include "key_router.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "recording_adapter.h"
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
constexpr int kInputs = 16;
using Inputs = std::vector<std::uint16_t>;

// The last match: a Repeater that changed its model keeps the old delegates
// in the tree until they are deleted, ahead of the new ones.
QQuickItem* named(QQuickItem* item, const QString& name) {
    const QList<QQuickItem*> kids = item->childItems();
    for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
        if (QQuickItem* f = named(*it, name)) return f;
    }
    return item->objectName() == name ? item : nullptr;
}

QVariantMap row(const char* count, bool stereo, bool aux, const char* output, const char* name = "",
                int input = -1) {
    return QVariantMap{{"count", count}, {"stereo", stereo}, {"aux", aux}, {"output", output},
                       {"name", name}, {"input", input}};
}

// A session with no tracks on a device of 16 inputs and 8 outputs, the
// dialog open in Main.qml with the I/O model the picker lists.
struct Rig {
    KeyMap map;
    test::RecordingAdapter engine{16, api::testing::FakeEngine::engine_commands()};
    ModelDocument doc{make_empty_session(0, kRate)};
    SyntheticPeakSource peaks{kRate, 120.0};
    SessionModel session{doc, peaks, true};
    IoSetupModel io{doc, session};
    std::unique_ptr<KeyRouter> router;
    std::unique_ptr<ShellModel> shell;
    QQuickView view;
    QQuickItem* root = nullptr;
    QQuickItem* panel = nullptr;
    std::vector<bool> armed = std::vector<bool>(16, false);

    bool open() {
        std::string err;
        if (!KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err)) return false;
        router = std::make_unique<KeyRouter>(map, engine.info().implemented_commands,
                                             [this](const std::string& c, const CommandContext& ctx) {
                                                 return engine.send(c, ctx);
                                             });
        session.installCommands(router->local());
        router->prepare(qt_device_chords(true));
        shell = std::make_unique<ShellModel>(engine, *router);
        session.setEngineTracks([this]() { return armed; }, []() { return 16; });
        session.setCaptureChannels([]() { return kInputs; });
        session.setDevice([]() { return DeviceOutputs{8, {}}; });
        io.setEngine([]() { return kInputs; }, []() { return 8; }, []() { return false; },
                     [](int) { return false; });
        view.resize(1280, 800);
        view.setInitialProperties({{"shell", QVariant::fromValue(shell.get())},
                                   {"session", QVariant::fromValue(&session)},
                                   {"io", QVariant::fromValue(static_cast<QObject*>(&io))}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        if (view.status() != QQuickView::Ready) return false;
        shell->routeKeysFrom(&view);
        view.show();
        if (!QTest::qWaitForWindowExposed(&view)) return false;
        root = view.rootObject();
        shell->invoke(QStringLiteral("track.new"), -1);
        panel = named(root, QStringLiteral("newTracksPanel"));
        return panel != nullptr && panel->isVisible();
    }
    QQuickItem* item(const QString& name) { return named(root, name); }
    QQuickItem* item(const char* name) { return named(root, QString::fromLatin1(name)); }
    // The dialog's own picker: the Edit window has one with the same names.
    QQuickItem* pick(const char* name) {
        // A Repeater that changed its model leaves the old buttons until deleted.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QQuickItem* p = named(root, QStringLiteral("newTracksInputPicker"));
        return p == nullptr ? nullptr : named(p, QString::fromLatin1(name));
    }
    void click(QQuickItem* it) {
        // A Grid places new buttons on the next polish: lay out first, so the
        // point clicked is where the button is drawn.
        view.grabWindow();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                          it->mapToScene(QPointF(it->width() / 2, it->height() / 2)).toPoint());
    }
    void key(int k) { QTest::keyClick(&view, static_cast<Qt::Key>(k)); }
    // The Repeater rebuilds its rows; the old ones go before anything is found.
    void rows(QVariantList r) {
        panel->setProperty("rows", r);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
    }
    QString spec() const { return panel->property("spec").toString(); }
    QString problem() { return item("newTracksProblem")->property("text").toString(); }
    bool create() {
        click(item("newTracksCreate"));
        return !panel->isVisible();
    }
    const Snapshot& snap() const { return doc.snapshot(); }
    const TrackMix& mix(std::size_t t) const { return *snap().mix.find(snap().edit->tracks[t]->id); }
    // The device output a track or bus plays on, through the path bus.
    std::pair<int, int> hardware_of(Id output) const {
        for (const Bus& b : snap().edit->buses) {
            if (b.id == output) return {b.hardware, b.hardware_width};
        }
        return {-1, 0};
    }
};

// 5 Mono Audio, auto inputs, Out 1-2.
int test_mono_auto_to_device() {
    Rig r;
    CHECK(r.open());
    r.rows({row("5", false, false, "h0w2")});
    CHECK(r.item("newTracksInput0")->property("text").toString() == QStringLiteral("In 1…"));
    CHECK(r.item("newTracksInput0")->property("auto").toBool());
    CHECK(r.create());
    CHECK(r.snap().edit->tracks.size() == 5);
    for (std::size_t t = 0; t < 5; ++t) {
        CHECK(r.mix(t).input == Inputs{static_cast<std::uint16_t>(t)});
        CHECK(r.hardware_of(r.snap().edit->tracks[t]->output) == std::make_pair(0, 2));
    }
    return 0;
}

// 2 Stereo Audio In 7-8, picked in the chooser: it opens, lists pairs only,
// and the pick lands in the tracks' inputs (7-8, then 9-10).
int test_stereo_picked_pair() {
    Rig r;
    CHECK(r.open());
    r.rows({row("2", true, false, "master", "Keys")});
    r.click(r.item("newTracksInput0"));
    QQuickItem* picker = r.pick("ioInputPicker");
    CHECK(picker != nullptr && picker->isVisible());
    CHECK(r.pick("ioPick0")->property("text").toString() == QStringLiteral("In 1-2"));
    CHECK(r.pick("ioPick1") == nullptr && r.pick("ioPickAuto")->isVisible());
    r.click(r.pick("ioPick6"));
    CHECK(!picker->isVisible());
    CHECK(r.spec() == QStringLiteral("2:stereo:audio:master:Keys:i6;;1"));
    CHECK(r.item("newTracksInput0")->property("text").toString() == QStringLiteral("In 7-8…"));
    CHECK(!r.item("newTracksInput0")->property("auto").toBool());
    CHECK(r.create());
    CHECK(r.snap().edit->tracks.size() == 2);
    CHECK((r.mix(0).input == Inputs{6, 7}) && (r.mix(1).input == Inputs{8, 9}));
    CHECK(r.snap().edit->tracks[0]->name == "Keys 1" && r.snap().edit->tracks[1]->name == "Keys 2");
    return 0;
}

// A picked mono row keeps its inputs; the auto row fills around it; Auto
// in the chooser goes back.
int test_mono_picked_and_auto() {
    Rig r;
    CHECK(r.open());
    r.rows({row("3", false, false, "master"), row("2", false, false, "master")});
    r.click(r.item("newTracksInput0"));
    r.click(r.pick("ioPick0"));   // In 1 picked...
    r.click(r.item("newTracksInput0"));
    CHECK(r.pick("ioPick0")->property("active").toBool());
    r.click(r.pick("ioPickAuto"));   // ...then back to auto
    CHECK(r.spec().startsWith(QStringLiteral("3:mono:audio:master::auto,")));
    r.click(r.item("newTracksInput0"));
    r.click(r.pick("ioPick2"));   // In 3
    CHECK(r.item("newTracksInput0")->property("text").toString() == QStringLiteral("In 3…"));
    CHECK(r.item("newTracksInput1")->property("text").toString() == QStringLiteral("In 1…"));
    CHECK(r.create());
    CHECK(r.snap().edit->tracks.size() == 5);
    CHECK(r.mix(0).input == Inputs{2} && r.mix(1).input == Inputs{3} && r.mix(2).input == Inputs{4});
    CHECK(r.mix(3).input == Inputs{0} && r.mix(4).input == Inputs{1});
    return 0;
}

// 1 Stereo Aux Input: its input is its own bus (Bus 1), not pickable; a
// mono audio row feeds a new aux; the aux plays on Out 3-4.
int test_aux_from_bus() {
    Rig r;
    CHECK(r.open());
    r.rows({row("1", true, true, "h2w2", "Drums"), row("2", false, false, "new")});
    CHECK(r.item("newTracksInput0")->property("text").toString() == QStringLiteral("Bus 1"));
    r.click(r.item("newTracksInput0"));
    CHECK(!r.pick("ioInputPicker")->isVisible());
    CHECK(r.item("newTracksWhy")->property("text").toString().contains(QStringLiteral("own bus")));
    CHECK(r.create());
    const auto& buses = r.snap().edit->buses;
    const Bus* drums = nullptr;
    const Bus* fresh = nullptr;
    for (const Bus& b : buses) {
        if (b.name == "Drums") drums = &b;
        if (b.name == "Aux 1") fresh = &b;
    }
    CHECK(drums != nullptr && fresh != nullptr);
    CHECK(r.hardware_of(drums->output) == std::make_pair(2, 2));
    CHECK(r.snap().edit->tracks.size() == 2);
    CHECK(r.snap().edit->tracks[0]->output == fresh->id && r.snap().edit->tracks[1]->output == fresh->id);
    return 0;
}

// Mono and stereo audio to the Main and to a mono device output, in one go.
int test_mixed_rows() {
    Rig r;
    CHECK(r.open());
    r.rows({row("1", false, false, "h4w1", "Vox"), row("2", true, false, "master")});
    CHECK(r.create());
    CHECK(r.snap().edit->tracks.size() == 3);
    CHECK(r.snap().edit->tracks[0]->name == "Vox" && r.mix(0).input == Inputs{0});
    CHECK(r.hardware_of(r.snap().edit->tracks[0]->output) == std::make_pair(4, 1));
    CHECK((r.mix(1).input == Inputs{2, 3}) && (r.mix(2).input == Inputs{4, 5}));
    CHECK(r.snap().edit->tracks[1]->output == kMasterOutput);
    return 0;
}

// The Output column has the Out chooser's sections, numbers only.
int test_output_sections() {
    Rig r;
    CHECK(r.open());
    r.click(r.item("newTracksOutput0"));
    CHECK(r.item("newTracksOutputList")->isVisible());
    CHECK(r.item("newTracksOutputSectionoutput") != nullptr);
    // The list scrolls; the Main is its last entry, under its own heading.
    const QVariantList outs = r.panel->property("outputs").toList();
    CHECK(outs.first().toMap().value("label").toString() == QStringLiteral("Out 1"));
    CHECK(outs.last().toMap().value("label").toString() == QStringLiteral("Main"));
    CHECK(outs.last().toMap().value("section").toString() == QStringLiteral("main"));
    r.click(r.item("newTracksOutputChoice8"));   // 8 mono outputs, then Out 1-2
    CHECK(r.spec().contains(QStringLiteral(":h0w2:")));
    return 0;
}

// What cannot be made says why inline, and Create makes nothing.
int test_refusals() {
    Rig r;
    CHECK(r.open());
    const std::vector<std::pair<QVariantMap, const char*>> bad{
        {row("0", false, false, "master"), "1 to 255"},
        {row("x", false, false, "master"), "not a number"},
        {row("300", false, false, "master"), "1 to 255"},
        {row("2", true, false, "master", "", 14), "the device has 16"},
        {row("4", false, false, "master", "", 13), "the device has 16"},
        {row("1", true, true, "master", "", 2), "own bus"},
    };
    for (const auto& b : bad) {
        r.rows({b.first});
        CHECK(r.item("newTracksProblem")->isVisible());
        CHECK(r.problem().contains(QLatin1String(b.second)));
        CHECK(!r.item("newTracksCreate")->property("available").toBool());
        r.click(r.item("newTracksCreate"));
        r.key(Qt::Key_Return);
        CHECK(r.panel->isVisible() && r.snap().edit->tracks.empty() && r.snap().edit->buses.size() <= 1);
    }
    // A pick on the last pair fits.
    r.rows({row("1", true, false, "master", "", 14)});
    CHECK(!r.item("newTracksProblem")->isVisible());
    return 0;
}

// Tab walks the fields, Space opens the input chooser, Esc closes it and
// not the dialog, + and - add and remove rows, Return creates, Esc cancels.
int test_keyboard() {
    Rig r;
    CHECK(r.open());
    QQuickItem* count = r.item("newTracksCount0");
    CHECK(count != nullptr);
    r.key(Qt::Key_Tab);
    CHECK(r.item("newTracksWidth0")->hasActiveFocus());
    r.key(Qt::Key_Plus);
    CHECK(r.panel->property("rows").toList().size() == 2);
    r.key(Qt::Key_Minus);
    CHECK(r.panel->property("rows").toList().size() == 1);
    // The keys are back on the count of the row left.
    r.key(Qt::Key_Tab);
    CHECK(r.item("newTracksWidth0")->hasActiveFocus());
    r.key(Qt::Key_Tab);
    CHECK(r.item("newTracksType0")->hasActiveFocus());
    r.key(Qt::Key_Tab);
    CHECK(r.item("newTracksInput0")->hasActiveFocus());
    r.key(Qt::Key_Space);
    CHECK(r.pick("ioInputPicker")->isVisible());
    r.key(Qt::Key_Escape);
    CHECK(!r.pick("ioInputPicker")->isVisible() && r.panel->isVisible());
    r.key(Qt::Key_Escape);
    CHECK(!r.panel->isVisible() && r.snap().edit->tracks.empty());
    r.shell->invoke(QStringLiteral("track.new"), -1);
    r.key(Qt::Key_Return);
    CHECK(!r.panel->isVisible() && r.snap().edit->tracks.size() == 1);
    return 0;
}

// The grid fits a 1280-pixel window with every column visible.
int test_fits() {
    Rig r;
    CHECK(r.open());
    CHECK(r.panel->width() <= 1280 - 32);
    QQuickItem* name = r.item("newTracksName0");
    const QPointF right = name->mapToItem(r.root, QPointF(name->width(), 0));
    CHECK(right.x() <= 1280);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (test_mono_auto_to_device() || test_stereo_picked_pair() || test_mono_picked_and_auto() ||
        test_aux_from_bus() || test_mixed_rows() || test_output_sections() || test_refusals() ||
        test_keyboard() || test_fits()) {
        return 1;
    }
    std::printf("ui new tracks rows: ok\n");
    return 0;
}
