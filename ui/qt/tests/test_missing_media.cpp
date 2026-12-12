// SPDX-License-Identifier: GPL-3.0-or-later
//
// Missing audio files (ADR-0301, protocol 104) against the fake engine: the
// standing set becomes one entry per file; Skip is interface state and never
// touches the document; Locate sends RelinkSource (copying a file from
// outside the session in, never overwriting one) and Undo Locate sends the
// old path back; refusals are held; the clips of a missing source are drawn
// hatched; the dialog loads. The fake opens no file: the test says what is
// missing. Nothing waits on a clock.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QTemporaryDir>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "edit_controller.h"
#include "missing_media_model.h"
#include "notification_feed.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"
#include "timeline_scene.h"

using namespace sonora;
using namespace sonora::ui;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

QObject* find(QObject* root, const char* name) {
    if (root->objectName() == QLatin1String(name)) return root;
    for (QObject* c : root->children()) {
        if (QObject* f = find(c, name)) return f;
    }
    if (auto* item = qobject_cast<QQuickItem*>(root)) {
        for (QQuickItem* c : item->childItems()) {
            if (QObject* f = find(c, name)) return f;
        }
    }
    return nullptr;
}

void write(const QString& path, const char* bytes) {
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write(bytes);
    else std::fprintf(stderr, "cannot write %s\n", qPrintable(path));
}

QByteArray read(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<unreadable>");
}

struct Rig {
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(2, 48000)};
    std::vector<CommandOutcome> outcomes;
    QTemporaryDir folder;
    bool recording = false;
    MissingMediaModel missing{MissingMediaModel::Hooks{
        [this](const model::Operation& op, std::string& why) { return doc.submit(op, why); },
        [this] { return folder.path(); }, [this] { return recording; }}};

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 2;
        return c;
    }
    Rig() : fake(config()) {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) { doc.receive(u, r); });
        engine.setMissingMediaSink([this](const api::EngineEvent& e) { missing.on_event(e); });
        std::string error;
        engine.connect(error);
        tick();
    }
    void tick() { engine.poll(outcomes); }

    // A source in the pool, as an import would leave it.
    model::Id add_source(const std::string& path) {
        model::AddSource s;
        s.source.id = doc.reserve_id();
        s.source.path = path;
        s.source.length = 48000;
        std::string why;
        if (!doc.submit(s, why)) std::fprintf(stderr, "add_source: %s\n", why.c_str());
        tick();
        return s.source.id;
    }
    std::string path_of(model::Id id) const {
        for (const model::Source& s : doc.snapshot().sources->sources) {
            if (s.id == id) return s.path;
        }
        return "<none>";
    }
    void say_missing(std::vector<api::MissingSource> sources) {
        api::MissingMedia m;
        m.total = sources.size();
        m.sources = std::move(sources);
        fake.set_missing(m);
        tick();
    }
    QString file(const QString& rel, const char* bytes = "RIFF") const {
        const QString p = folder.path() + "/" + rel;
        QDir().mkpath(QFileInfo(p).path());
        write(p, bytes);
        return p;
    }
};

api::MissingSource missing_of(model::Id id, const char* path, uint32_t clips = 1) {
    return api::MissingSource{id, path, "not found", clips};
}

void the_set_becomes_entries_and_skip_only_quietens() {
    Rig r;
    const model::Id kick = r.add_source("Audio Files/Kick_01.wav");
    r.say_missing({missing_of(kick, "Audio Files/Kick_01.wav", 3)});
    CHECK(r.missing.count() == 1);
    const QStringList notices = r.missing.notices();
    CHECK(notices.size() == 1);
    CHECK(notices[0].contains("Kick_01.wav") && notices[0].contains("3 clips") &&
          notices[0].contains("not found") && notices[0].contains("Audio Files/Kick_01.wav"));
    CHECK(r.missing.sourceIds().count(kick) == 1);

    NotificationFeed feed;
    feed.setSource("missing-media", r.missing.notices(), NotificationFeed::Warning);
    CHECK(feed.heldCount() == 1 && feed.toasts().size() == 1);

    const std::string before = r.path_of(kick);
    const uint64_t revision = r.doc.snapshot().revision;
    r.missing.skip(static_cast<double>(kick));
    feed.setSource("missing-media", r.missing.notices(), NotificationFeed::Warning);
    feed.setSource("missing-media-skipped", r.missing.skippedNotices(), NotificationFeed::Info, true);
    // Quiet: no badge, no toast; still listed, and still hatched in the Edit window.
    CHECK(r.missing.notices().isEmpty() && r.missing.skippedNotices().size() == 1);
    CHECK(feed.heldCount() == 0 && feed.toasts().isEmpty() && feed.entries().size() == 2);
    CHECK(r.missing.sourceIds().count(kick) == 1);
    // Skip is interface state: the document did not change, nothing was sent.
    CHECK(r.path_of(kick) == before && r.doc.snapshot().revision == revision);
    CHECK(r.fake.relink_log().empty());

    // The file came back: the entry clears. Missing again later, it warns again.
    r.say_missing({});
    CHECK(r.missing.count() == 0 && r.missing.sourceIds().empty());
    r.say_missing({missing_of(kick, "Audio Files/Kick_01.wav")});
    CHECK(r.missing.notices().size() == 1 && r.missing.skippedNotices().isEmpty());
}

void a_late_attach_is_sent_the_set_and_many_files_make_one_summary() {
    api::testing::FakeEngine::Config c;
    c.tracks = 2;
    api::testing::FakeEngine fake(c);
    api::MissingMedia m;
    for (uint64_t id = 1; id <= 6; ++id) m.sources.push_back(missing_of(id, ("Audio Files/f" + std::to_string(id) + ".wav").c_str()));
    m.total = m.sources.size();
    fake.set_missing(m);   // before any client is attached
    ControlAdapter engine(fake);
    MissingMediaModel model{MissingMediaModel::Hooks{}};
    engine.setMissingMediaSink([&](const api::EngineEvent& e) { model.on_event(e); });
    std::string error;
    CHECK(engine.connect(error));
    std::vector<CommandOutcome> out;
    engine.poll(out);
    CHECK(model.count() == 6);
    CHECK(model.notices().size() == 1 && model.notices()[0] == "6 audio files are missing");
    CHECK(model.entries().size() == 6);   // the list dialog has each
    // Skipping the summary skips them all.
    model.skipText(model.notices()[0]);
    CHECK(model.notices().isEmpty() && model.skippedNotices().size() == 1);
}

void locate_inside_the_folder_sends_a_relative_path_and_undo_sends_the_old_one() {
    Rig r;
    const model::Id kick = r.add_source("Audio Files/Kick_Old.wav");
    r.say_missing({missing_of(kick, "Audio Files/Kick_Old.wav", 2)});
    const QString found = r.file("Audio Files/Kick_01.wav");
    CHECK(r.missing.locate(static_cast<double>(kick), found));
    r.tick();
    CHECK(r.fake.relink_log().size() == 1);
    CHECK(r.fake.relink_log()[0].first == kick && r.fake.relink_log()[0].second == "Audio Files/Kick_01.wav");
    CHECK(r.path_of(kick) == "Audio Files/Kick_01.wav");
    CHECK(r.missing.refusal().isEmpty() && r.missing.canUndoLocate());
    CHECK(r.missing.undoText().contains("Kick_Old.wav"));

    // The engine says the file plays now; the entry is gone.
    r.say_missing({});
    CHECK(r.missing.count() == 0);
    // Undo Locate: the previous path goes back as RelinkSource, in the doc too.
    CHECK(r.missing.undoLocate());
    r.tick();
    CHECK(r.fake.relink_log().size() == 2);
    CHECK(r.fake.relink_log()[1].second == "Audio Files/Kick_Old.wav");
    CHECK(r.path_of(kick) == "Audio Files/Kick_Old.wav");
    CHECK(!r.missing.canUndoLocate());
    CHECK(!r.missing.undoLocate() && !r.missing.refusal().isEmpty());
}

void locate_outside_the_folder_copies_and_never_overwrites() {
    Rig r;
    const model::Id kick = r.add_source("Audio Files/Kick_Old.wav");
    r.say_missing({missing_of(kick, "Audio Files/Kick_Old.wav")});
    QTemporaryDir elsewhere;
    const QString outside = elsewhere.path() + "/Kick_01.wav";
    write(outside, "outside bytes");
    // A file of that name already in the session's folder, which must survive.
    const QString existing = r.file("Audio Files/Kick_01.wav", "existing bytes");

    CHECK(r.missing.locate(static_cast<double>(kick), outside));
    r.tick();
    CHECK(r.fake.relink_log().size() == 1);
    CHECK(r.fake.relink_log()[0].second == "Audio Files/Kick_01 2.wav");
    CHECK(read(existing) == "existing bytes");
    CHECK(read(r.folder.path() + "/Audio Files/Kick_01 2.wav") == "outside bytes");
    CHECK(!QFile::exists(r.folder.path() + "/Audio Files/Kick_01 2.wav.part"));
    CHECK(QFile::exists(outside));   // the original is the operator's, untouched
}

void refusals_are_held_and_leave_nothing_behind() {
    Rig r;
    const model::Id kick = r.add_source("Audio Files/Kick_Old.wav");
    const model::Id taken = r.add_source("Audio Files/x.wav");
    r.say_missing({missing_of(kick, "Audio Files/Kick_Old.wav")});

    // Not a file.
    CHECK(!r.missing.locate(static_cast<double>(kick), r.folder.path() + "/nothing.wav"));
    CHECK(r.missing.refusal().contains("not a file"));
    // A file that is not missing (any more).
    CHECK(!r.missing.locate(static_cast<double>(taken), r.file("Audio Files/y.wav")));
    CHECK(r.missing.refusal().contains("not missing"));
    // While a take records: the words both engines use, and nothing was sent.
    r.recording = true;
    CHECK(!r.missing.locate(static_cast<double>(kick), r.file("Audio Files/Kick_01.wav")));
    CHECK(r.missing.refusal().toStdString() == api::missing_media_relink_recording());
    r.recording = false;
    CHECK(r.fake.relink_log().empty());
    // Held: a new report does not clear it; the next action does.
    r.say_missing({missing_of(kick, "Audio Files/Kick_Old.wav", 2)});
    CHECK(!r.missing.refusal().isEmpty());

    // A path another source names: the session refuses, and the copy made for
    // it is taken away again.
    QTemporaryDir elsewhere;
    const QString outside = elsewhere.path() + "/x.wav";
    write(outside, "bytes");
    CHECK(!r.missing.locate(static_cast<double>(kick), outside));
    CHECK(r.missing.refusal().contains("refused"));
    CHECK(!QFile::exists(r.folder.path() + "/Audio Files/x.wav"));
    CHECK(r.path_of(kick) == "Audio Files/Kick_Old.wav");
    CHECK(!r.missing.canUndoLocate());

    // A new session forgets what the last one skipped, located and refused.
    r.missing.skip(static_cast<double>(kick));
    r.missing.reset();
    CHECK(r.missing.refusal().isEmpty() && r.missing.skippedNotices().isEmpty() &&
          r.missing.notices().size() == 1);
}

void a_report_this_version_cannot_read_is_refused_loudly() {
    Rig r;
    const model::Id kick = r.add_source("Audio Files/Kick_01.wav");
    r.say_missing({missing_of(kick, "Audio Files/Kick_01.wav")});
    api::EngineEvent bad;
    bad.kind = api::EventKind::MissingMedia;
    bad.text = "not a report";
    bad.frame = 1;
    r.missing.on_event(bad);
    CHECK(r.missing.refusal().contains("not understood"));
    CHECK(r.missing.count() == 1);   // the set as it stood
}

void the_browser_lists_folders_then_wav_files() {
    Rig r;
    const model::Id kick = r.add_source("Audio Files/Kick_Old.wav");
    r.say_missing({missing_of(kick, "Audio Files/Kick_Old.wav")});
    r.file("Audio Files/b.wav");
    r.file("Audio Files/a.WAV");
    r.file("Audio Files/notes.txt");
    r.file("Audio Files/sub/inner.wav");
    r.missing.beginLocate(static_cast<double>(kick));
    CHECK(r.missing.listOpen() && r.missing.locating() == static_cast<double>(kick));
    const QVariantList entries = r.missing.browseEntries();
    CHECK(entries.size() == 3);
    CHECK(entries[0].toMap().value("directory").toBool() && entries[0].toMap().value("name") == "sub");
    CHECK(entries[1].toMap().value("name") == "a.WAV" && entries[2].toMap().value("name") == "b.wav");
    r.missing.browse(r.folder.path() + "/Audio Files/sub");
    CHECK(r.missing.browseEntries().size() == 1);
    r.missing.browseUp();
    CHECK(r.missing.browseFolder() == r.folder.path() + "/Audio Files");
    CHECK(r.missing.chooseFile(r.folder.path() + "/Audio Files/a.WAV"));
    CHECK(r.missing.locating() == 0.0);
    r.tick();
    CHECK(r.fake.relink_log().size() == 1 && r.fake.relink_log()[0].second == "Audio Files/a.WAV");
}

void clips_of_a_missing_source_are_hatched() {
    const model::Snapshot snap = make_demo_session(1, 48000);
    const model::Region& region = snap.edit->tracks.front()->playlists.front()->regions.front();
    const model::Id source = region.channels.front().source;
    ModelDocument doc(snap);
    EditController c(doc);
    SyntheticPeakSource peaks(48000, 120.0);
    c.set_viewport(1200, 400);
    const auto stripes = [&](const std::set<model::Id>* missing) {
        ViewState v = c.view();
        v.missing_sources = missing;
        Scene s;
        build_timeline_scene(doc.snapshot(), v, c.selection(), Drag{}, false, GridValue{}, peaks, s);
        std::size_t n = 0;
        for (const SceneRect& rect : s.flat()) n += rect.argb == 0x8ce8b04bu ? 1 : 0;
        return n;
    };
    const std::set<model::Id> none, other{source + 1000}, hit{source};
    CHECK(stripes(nullptr) == 0 && stripes(&none) == 0 && stripes(&other) == 0);
    CHECK(stripes(&hit) > 0);
}

void the_dialog_loads_with_locate_and_skip() {
    Rig r;
    const model::Id kick = r.add_source("Audio Files/Kick_01.wav");
    r.say_missing({missing_of(kick, "Audio Files/Kick_01.wav")});
    r.missing.setListOpen(true);
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/MissingMediaDialog.qml")));
    QVariantMap props;
    props.insert("model", QVariant::fromValue(static_cast<QObject*>(&r.missing)));
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    if (o == nullptr) return;
    CHECK(find(o, "missingMediaDialog") != nullptr && o->property("visible").toBool());
    CHECK(find(o, "missingLocate") != nullptr && find(o, "missingSkip") != nullptr);
    delete o;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    the_set_becomes_entries_and_skip_only_quietens();
    a_late_attach_is_sent_the_set_and_many_files_make_one_summary();
    locate_inside_the_folder_sends_a_relative_path_and_undo_sends_the_old_one();
    locate_outside_the_folder_copies_and_never_overwrites();
    refusals_are_held_and_leave_nothing_behind();
    a_report_this_version_cannot_read_is_refused_loudly();
    the_browser_lists_folders_then_wav_files();
    clips_of_a_missing_source_are_hatched();
    the_dialog_loads_with_locate_and_skip();
    if (failures == 0) std::printf("test_ui_missing_media: all passed\n");
    return failures == 0 ? 0 : 1;
}
