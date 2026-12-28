// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Drum Kit Maker over a scripted analyser and a scripted engine: hit
// files added, saved and loaded with no separator; a song analysed, one hit
// rejected, one accepted, saved; and the window's QML loads and follows.
// Synthetic audio only.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include <QStringList>

#include "drum_kit_controller.h"
#include "register_types.h"
#include "sonora/drumkit/fakes.h"
#include "sonora/drumkit/kit_file.h"
#include "sonora/ui_drum_kit/clips.h"

using namespace sonora;
using namespace sonora::ui;
namespace dk = sonora::ui_drum_kit;
namespace fs = std::filesystem;

namespace {

int failures = 0;
#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

std::string arg_after(const std::vector<std::string>& args, const std::string& name) {
    for (std::size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == name) return args[i + 1];
    return {};
}

// What `sonora-analyze drum-kit` would write.
void write_answer(const std::vector<std::string>& args) {
    const std::string out = arg_after(args, "--out");
    std::string why;
    if (args[1] == "analyze") {
        std::string text;
        CHECK(drumkit::hit_doc_to_json(drumkit::fake_hit_doc(), text, why));
        std::ofstream(out, std::ios::binary) << text;
    } else if (args[1] == "build") {
        drumkit::DrumKit kit = drumkit::fake_kit();
        kit.name = arg_after(args, "--name");
        CHECK(drumkit::write_kit(out, kit, why));
    }
}

struct Rig {
    const fs::path root = fs::temp_directory_path() / "sonora-ui-drum-kit-window";
    std::vector<std::pair<std::string, std::string>> sent;
    std::uint64_t seq = 10;
    std::unique_ptr<DrumKitController> c;

    Rig() {
        fs::remove_all(root);
        fs::create_directories(root / "hits");
        DrumKitController::Hooks h;
        h.target = [](int track, int slot, DrumKitController::Target& out) {
            if (track != 0 || slot != 0) return false;
            out = {7, "org.sonora.drumtrigger", "Snare"};
            return true;
        };
        h.send = [this](const std::string& command, const std::string& argument) {
            sent.push_back({command, argument});
            return ++seq;
        };
        h.preview_available = h.files_available = [] { return true; };
        h.recording = [] { return false; };
        h.folders = {(root / "kits").string(), {}};
        h.work_dir = (root / "work").string();
        h.start_folder = (root / "hits").string();
        c = std::make_unique<DrumKitController>(h, [](std::string&) {
            auto r = std::make_unique<dk::FakeKitRunner>();
            r->on_start = write_answer;
            return std::unique_ptr<dk::KitRunner>(std::move(r));
        });
    }
    ~Rig() {
        c.reset();
        fs::remove_all(root);
    }
    QVariant v(const char* key) const { return c->view().value(QLatin1String(key)); }
};

void from_hit_files() {
    Rig r;
    const QString snare = QString::fromStdString((r.root / "hits" / "snare.wav").string());
    std::string why;
    CHECK(dk::write_sample_clip(drumkit::fake_kit(), drumkit::Drum::Snare, snare.toStdString(), why));
    r.c->open(0, 0);
    CHECK(r.v("canLoad").toBool());
    CHECK(r.c->browser().value("entries").toList().size() == 1);
    r.c->playFile(snare);
    CHECK(r.sent.back().first == "loop.preview.start" && r.v("playing").toBool());
    r.c->addHit(snare, "snare");
    CHECK(r.v("files").toMap().value("snare").toList().size() == 1);
    r.c->addHit(snare, "floor_tom");
    CHECK(r.v("files").toMap().value("floor_tom").toList().size() == 1);
    // Asked for again while open, from a menu and then from the plug-in.
    CHECK(!r.c->open(-1, -1) && !r.v("canLoad").toBool());
    CHECK(!r.c->open(0, 0) && r.v("canLoad").toBool());
    CHECK(r.v("files").toMap().value("snare").toList().size() == 1);
    CHECK(!r.c->close());  // unsaved, said once
    r.c->save(false);
    CHECK(!r.v("notice").toString().isEmpty());  // no name yet
    r.c->setName("Room");
    r.c->saveAndLoad();
    CHECK(r.c->kits().size() == 1);
    CHECK(r.c->kits()[0].toMap().value("drums").toStringList() == QStringList({"snare", "floor_tom"}));
    CHECK(r.sent.back().first == "plugin.file.set");
    CHECK(r.c->onFileReply(r.seq, true, ""));
    CHECK(!r.c->onFileReply(r.seq, true, ""));
    r.c->save(false);
    CHECK(r.v("nameTaken").toBool());
    r.c->playKit(r.c->kits()[0].toMap().value("path").toString(), "snare");
    CHECK(r.sent.back().first == "loop.preview.start");
    r.c->deleteKit(r.c->kits()[0].toMap().value("path").toString());
    CHECK(r.c->kits().isEmpty());
    CHECK(r.c->close());
    CHECK(!fs::exists(r.root / "work"));
}

void from_a_song() {
    Rig r;
    r.c->open(-1, -1);
    CHECK(!r.v("canLoad").toBool());
    r.c->setTab("song");
    r.c->setSource("/tmp/test-song.wav");
    r.c->setKind("drums");
    r.c->analyze();
    CHECK(r.v("busy").toBool());
    r.c->pollNow();
    CHECK(r.v("state").toString() == "reviewed");
    CHECK(r.c->hits().size() == 3);
    r.c->reject();
    CHECK(r.c->hits()[0].toMap().value("state").toString() == "rejected");
    r.c->accept();
    CHECK(r.v("canUndo").toBool());
    r.c->playSelected();
    r.c->pollNow();
    CHECK(r.sent.back().first == "loop.preview.start");
    r.c->setName("From song");
    r.c->save(false);
    r.c->pollNow();
    CHECK(r.c->kits().size() == 1);
    CHECK(r.c->close());
}

void the_window_loads() {
    Rig r;
    register_types();
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/DrumKitWindow.qml")));
    std::unique_ptr<QObject> window(
        component.createWithInitialProperties({{"controller", QVariant::fromValue<QObject*>(r.c.get())}}));
    if (!window) std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
    CHECK(window != nullptr);
    if (!window) return;
    // Qt 6.10 calls an item with no parent not visible, whatever it was set to.
    QQuickWindow shown_in;
    qobject_cast<QQuickItem*>(window.get())->setParentItem(shown_in.contentItem());
    QMetaObject::invokeMethod(window.get(), "show", Q_ARG(QVariant, 0), Q_ARG(QVariant, 0));
    CHECK(window->property("visible").toBool());
    for (const char* tab : {"song", "kits", "files"}) r.c->setTab(tab);
    CHECK(window->findChild<QObject*>("drumKitSave") != nullptr);
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    from_hit_files();
    from_a_song();
    the_window_loads();
    return failures == 0 ? 0 : 1;
}
