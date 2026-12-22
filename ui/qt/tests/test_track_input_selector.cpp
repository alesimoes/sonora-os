// SPDX-License-Identifier: GPL-3.0-or-later
//
// The track's input picked where the track is: TrackInputButton (the Edit
// header and the Mix strip wear it) and InputPicker (the one list, I/O Setup
// uses it too) loaded offscreen against one IoSetupModel shared by two
// "windows". The rules stay in IoSetupModel::setTrackInput; these tests pin
// that both paths reach it, that audio tracks alone have a button, and that a
// change in one window reads in the other.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtLogging>
#include <QTemporaryDir>
#include <QVariantMap>
#include <cstdio>
#include <memory>
#include <vector>

#include "io_names.h"
#include "interfaces_model.h"
#include "io_setup_model.h"
#include "peak_source.h"
#include "send_model.h"
#include "register_types.h"
#include "session_model.h"
#include "timeline_document.h"
#include "sonora/model/operations.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

constexpr int kInputs = 18;
constexpr int kStereo = 4;
constexpr int kMidi = 5;

struct Rig {
    ModelDocument doc{make_empty_session(4, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    IoSetupModel io{doc, session};
    bool recording = false;
    std::vector<bool> armed = std::vector<bool>(8, false);
    QTemporaryDir dir;
    // Built once the tracks are there: it lists the strips as it opens.
    std::unique_ptr<SendModel> sends;

    Rig() {
        io.setEngine([]() { return kInputs; }, []() { return 2; }, [this]() { return recording; },
                     [this](int i) { return i >= 0 && i < 8 && armed[static_cast<std::size_t>(i)]; });
        io.setNamesFile(io_names_path(dir.path().toStdString()));
        add(model::TrackKind::Audio, 2, {0, 1});
        add(model::TrackKind::Midi, 0, {});
        sends = std::make_unique<SendModel>(doc, session);
    }
    void add(model::TrackKind kind, std::uint16_t channels, std::vector<std::uint16_t> input) {
        model::AddTrack t;
        t.track = doc.reserve_id();
        t.playlist = doc.reserve_id();
        t.name = kind == model::TrackKind::Midi ? "Synth" : "Keys";
        t.playlist_name = t.name + ".01";
        t.kind = kind;
        t.channels = channels;
        t.mix.input = std::move(input);
        std::string why;
        doc.submit(t, why);
        session.documentUpdated();
    }
    std::vector<std::uint16_t> input_of(int row) const {
        const model::Snapshot& s = doc.snapshot();
        return s.mix.find(s.edit->tracks[static_cast<std::size_t>(row)]->id)->input;
    }
};

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* ch : item->childItems()) {
        if (QQuickItem* f = named(ch, name)) return f;
    }
    return nullptr;
}

QQuickItem* make(QQmlEngine& engine, const char* file, QVariantMap props) {
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/") + QString::fromLatin1(file)));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    return qobject_cast<QQuickItem*>(o);
}

QQuickItem* button(QQmlEngine& engine, Rig& r, int row) {
    return make(engine, "TrackInputButton.qml",
                {{"io", QVariant::fromValue(static_cast<QObject*>(&r.io))}, {"row", row}});
}

void click(QQuickItem* item) {
    QMetaObject::invokeMethod(item, "clicked", Q_ARG(QVariant, QVariant()));
}

int audio_tracks_alone_have_a_button() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    for (int row = 0; row <= kStereo; ++row) {
        QQuickItem* b = button(engine, r, row);
        CHECK(b != nullptr);
        CHECK(b->isVisible());
        CHECK(b->property("available").toBool());
        delete b;
    }
    QQuickItem* midi = button(engine, r, kMidi);
    CHECK(midi != nullptr && !midi->isVisible());
    delete midi;
    // A row that does not exist (a bus, the Master) has none either.
    QQuickItem* bus = button(engine, r, -1);
    CHECK(bus != nullptr && !bus->isVisible());
    delete bus;
    // No engine: the button is there and disabled, not missing.
    r.io.setEngine([]() { return -1; }, []() { return 0; }, []() { return false; }, [](int) { return false; });
    r.io.refresh();
    QQuickItem* b = button(engine, r, 0);
    CHECK(b->isVisible() && !b->property("available").toBool());
    delete b;
    return 0;
}

int both_windows_read_one_model() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQuickItem* header = button(engine, r, 0);
    QQuickItem* strip = button(engine, r, 0);
    QQuickItem* pair_header = button(engine, r, kStereo);
    QQuickItem* pair_strip = button(engine, r, kStereo);
    CHECK(header && strip && pair_header && pair_strip);
    CHECK(header->property("text").toString().startsWith(QStringLiteral("In 1")));

    // Mono: one input; picked from the header's list.
    QQuickItem* picker = make(engine, "InputPicker.qml",
                              {{"io", QVariant::fromValue(static_cast<QObject*>(&r.io))}, {"notice", true},
                               {"width", 800}, {"height", 600}});
    CHECK(picker != nullptr);
    QMetaObject::invokeMethod(picker, "open", Q_ARG(QVariant, QVariant::fromValue(header)), Q_ARG(QVariant, 0));
    CHECK(picker->property("row").toInt() == 0);
    QQuickItem* pick = named(picker, QStringLiteral("ioPick4"));
    CHECK(pick != nullptr);
    click(pick);
    CHECK(picker->property("row").toInt() == -1);
    CHECK(r.input_of(0) == std::vector<std::uint16_t>{4});
    // The strip's button reads the change made from the header's.
    CHECK(header->property("text").toString().startsWith(QStringLiteral("In 5")));
    CHECK(strip->property("text").toString() == header->property("text").toString());

    // Stereo: the first of the pair is picked, the next goes with it.
    QMetaObject::invokeMethod(picker, "open", Q_ARG(QVariant, QVariant::fromValue(pair_strip)),
                              Q_ARG(QVariant, kStereo));
    click(named(picker, QStringLiteral("ioPick2")));
    CHECK((r.input_of(kStereo) == std::vector<std::uint16_t>{2, 3}));
    CHECK(pair_header->property("text").toString().startsWith(QStringLiteral("In 3-4")));
    CHECK(pair_strip->property("text").toString() == pair_header->property("text").toString());

    // The pair's list greys the last input, which has no neighbour; the
    // model refuses it with I/O Setup's words either way.
    QMetaObject::invokeMethod(picker, "open", Q_ARG(QVariant, QVariant::fromValue(pair_header)),
                              Q_ARG(QVariant, kStereo));
    CHECK(!named(picker, QStringLiteral("ioPick17"))->property("available").toBool());
    CHECK(named(picker, QStringLiteral("ioPick16"))->property("available").toBool());
    click(named(picker, QStringLiteral("ioPick16")));
    CHECK((r.input_of(kStereo) == std::vector<std::uint16_t>{16, 17}));
    CHECK(!r.io.setTrackInput(kStereo, 17));
    CHECK(r.io.refusal().contains(QStringLiteral("has only 0 after it")));
    CHECK((r.input_of(kStereo) == std::vector<std::uint16_t>{16, 17}));
    delete picker;
    delete header;
    delete strip;
    delete pair_header;
    delete pair_strip;
    return 0;
}

int a_take_in_progress_refuses_and_the_notice_holds() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQuickItem* b = button(engine, r, 1);
    QQuickItem* picker = make(engine, "InputPicker.qml",
                              {{"io", QVariant::fromValue(static_cast<QObject*>(&r.io))}, {"notice", true},
                               {"width", 800}, {"height", 600}});
    CHECK(b && picker);
    // As a window hosts it: a parentless item has no effective visibility.
    QQuickWindow window;
    window.resize(800, 600);
    picker->setParentItem(window.contentItem());
    window.show();
    r.recording = true;
    r.armed[1] = true;
    const std::vector<std::uint16_t> before = r.input_of(1);
    QMetaObject::invokeMethod(picker, "open", Q_ARG(QVariant, QVariant::fromValue(b)), Q_ARG(QVariant, 1));
    click(named(picker, QStringLiteral("ioPick9")));
    CHECK(r.input_of(1) == before);
    CHECK(r.io.refusal().contains(QStringLiteral("change its input after the take")));
    // Held on screen, not a 2.5 s line: the notice is shown by the picker
    // until it is dismissed.
    QQuickItem* notice = named(picker, QStringLiteral("inputRefusal"));
    CHECK(notice != nullptr && notice->isVisible());
    click(named(picker, QStringLiteral("inputRefusalClose")));
    CHECK(r.io.refusal().isEmpty());
    delete picker;
    delete b;
    return 0;
}

QQuickItem* out_button(QQmlEngine& engine, Rig& r, int row) {
    return make(engine, "TrackOutputButton.qml",
                {{"io", QVariant::fromValue(static_cast<QObject*>(&r.io))},
                 {"sends", QVariant::fromValue(static_cast<QObject*>(r.sends.get()))},
                 {"row", row}});
}

// The Edit header and the Mix strip wear one Out button beside the In one:
// audio tracks alone have it, it reads where the fader feeds, a click opens
// the Mix strip's own chooser.
int the_output_button_reads_the_route_and_opens_the_chooser() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQuickItem* out = out_button(engine, r, 0);
    CHECK(out != nullptr && out->isVisible());
    CHECK(out->property("text").toString() == QStringLiteral("Out 1-2"));
    QQuickItem* midi = out_button(engine, r, kMidi);
    CHECK(midi != nullptr && !midi->isVisible());
    QQuickItem* none = make(engine, "TrackOutputButton.qml", {{"row", 0}});
    CHECK(none != nullptr && !none->isVisible());
    CHECK(!r.sends->chooserOpen());
    click(out);
    CHECK(r.sends->chooserOpen());
    delete out;
    delete midi;
    delete none;
    return 0;
}

// The header's compact buttons: an arrow and the value, never cut. Header
// widths are min(implicit, 54 or 62), so the value fits when implicit <= 54, and
// the words are in the hint.
int compact_labels_fit_and_say_it_in_the_hint() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    for (int row : {0, kStereo}) {
        QQuickItem* in = make(engine, "TrackInputButton.qml",
                              {{"io", QVariant::fromValue(static_cast<QObject*>(&r.io))},
                               {"row", row}, {"compact", true}});
        CHECK(in != nullptr);
        CHECK(in->property("implicitWidth").toDouble() <= 54);
        CHECK(in->property("text").toString().startsWith(QStringLiteral("In ")));
        CHECK(in->property("hint").toString().startsWith(QStringLiteral("Input: ")));
        delete in;
        QQuickItem* out = make(engine, "TrackOutputButton.qml",
                               {{"io", QVariant::fromValue(static_cast<QObject*>(&r.io))},
                                {"sends", QVariant::fromValue(static_cast<QObject*>(r.sends.get()))},
                                {"row", row}, {"compact", true}});
        CHECK(out != nullptr);
        CHECK(out->property("implicitWidth").toDouble() <= 62);
        CHECK(out->property("text").toString().endsWith(QStringLiteral("1-2")));
        CHECK(out->property("hint").toString() == QStringLiteral("Output: Master 1-2"));
        delete out;
    }
    return 0;
}

}  // namespace

// A QML TypeError in the picker's delegates reaches the message handler as a
// warning; the list must follow the inputs without one.
int g_qml_warnings = 0;
void count_warning(QtMsgType type, const QMessageLogContext&, const QString& text) {
    if ((type == QtWarningMsg || type == QtCriticalMsg) && text.contains(QStringLiteral("InputPicker.qml"))) {
        ++g_qml_warnings;
        std::fprintf(stderr, "%s\n", qPrintable(text));
    }
}

int the_list_follows_inputs_that_change_without_a_type_error() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    // As main() wires it: the headings come from a model of their own, so the
    // groups and the entries are two bindings over the same inputs.
    InterfacesModel interfaces;
    engine.rootContext()->setContextProperty(QStringLiteral("interfaces"), &interfaces);
    int inputs = 0;
    r.io.setEngine([&inputs]() { return inputs; }, []() { return 2; }, []() { return false; },
                   [](int) { return false; });
    g_qml_warnings = 0;
    const QtMessageHandler previous = qInstallMessageHandler(count_warning);
    QQuickItem* picker = make(engine, "InputPicker.qml",
                              {{"io", QVariant::fromValue(static_cast<QObject*>(&r.io))}, {"notice", true},
                               {"width", 800}, {"height", 600}});
    int rc = picker == nullptr ? 1 : 0;
    // None, then 18 (a report that arrives late), then fewer, then none again.
    for (int n : {0, 18, 6, 0, 18}) {
        if (rc != 0) break;
        inputs = n;
        r.io.refresh();
        for (int i = 0; i < 24; ++i) {
            const bool there = named(picker, QStringLiteral("ioPick%1").arg(i)) != nullptr;
            if (there != (i < n)) { rc = 1; std::fprintf(stderr, "n=%d i=%d there=%d\n", n, i, there); }
        }
    }
    // A stereo row lists pairs: half as many entries as the singles it came from.
    if (rc == 0) {
        QMetaObject::invokeMethod(picker, "openFor", Q_ARG(QVariant, QVariant::fromValue(picker)), Q_ARG(QVariant, 2),
                                  Q_ARG(QVariant, -1), Q_ARG(QVariant, QStringLiteral("Stereo")));
        if (named(picker, QStringLiteral("ioPick0")) == nullptr || named(picker, QStringLiteral("ioPick1")) != nullptr)
            rc = 1;
        inputs = 4;
        r.io.refresh();
        if (named(picker, QStringLiteral("ioPick2")) == nullptr || named(picker, QStringLiteral("ioPick4")) != nullptr)
            rc = 1;
        QMetaObject::invokeMethod(picker, "close");
    }
    qInstallMessageHandler(previous);
    delete picker;
    CHECK(rc == 0);
    CHECK(g_qml_warnings == 0);
    return 0;
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (audio_tracks_alone_have_a_button() != 0) return 1;
    if (both_windows_read_one_model() != 0) return 1;
    if (a_take_in_progress_refuses_and_the_notice_holds() != 0) return 1;
    if (the_output_button_reads_the_route_and_opens_the_chooser() != 0) return 1;
    if (compact_labels_fit_and_say_it_in_the_hint() != 0) return 1;
    if (the_list_follows_inputs_that_change_without_a_type_error() != 0) return 1;
    std::printf("test_track_input_selector: all passed\n");
    return 0;
}
