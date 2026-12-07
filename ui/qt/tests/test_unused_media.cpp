// SPDX-License-Identifier: GPL-3.0-or-later
//
// Remove unused audio, the session trash and remove unused tracks (ADR-0358)
// against the fake engine. The models: the list is read page by page and
// shown whole, `more` and `unlisted` are said, only ticked files move, every
// refusal is held, a disk that stops part way is also a notice, and Empty
// Trash deletes only the batches its question named. The window: the menu
// rows are absent without the capability, Return in the Empty Trash question
// deletes nothing, and Remove Unused Tracks is one undo step. Waits are
// counted in polls, never on a clock.
#include <memory>
#include <vector>

#include "control_adapter.h"
#include "menu_fixture.h"
#include "session_trash_model.h"
#include "unused_media_host.h"
#include "unused_media_model.h"
#include "unused_tracks.h"

using namespace menu_test;
using sonora::api::UnusedMediaEntry;
using sonora::api::UnusedMediaRefusal;

namespace {

using Fake = api::testing::FakeEngine;

UnusedMediaEntry entry(const std::string& path, uint64_t bytes) {
    UnusedMediaEntry e;
    e.path = path;
    e.bytes = bytes;
    e.last_modified_ms = 1800000000000ull;
    return e;
}

Fake::Config config(std::vector<UnusedMediaEntry> media) {
    Fake::Config c;
    c.tracks = 3;
    c.capabilities.push_back(api::kCapabilityUnusedMedia);
    c.unused_media = std::move(media);
    return c;
}

std::vector<UnusedMediaEntry> three() {
    return {entry("Audio Files/a.wav", 1000000), entry("Audio Files/b.wav", 2000000),
            entry("Audio Files/c.wav", 4000000)};
}

bool has(const QString& text, const char* part) { return text.contains(QLatin1String(part)); }

struct Rig {
    Fake fake;
    ControlAdapter engine{fake};
    bool recording = false;
    QStringList notices;
    std::vector<std::string> sent;
    std::unique_ptr<UnusedMediaModel> media;
    std::unique_ptr<SessionTrashModel> trash;

    explicit Rig(Fake::Config c) : fake(std::move(c)) {
        std::string error;
        engine.connect(error);
        UnusedMediaLink link;
        link.available = [] { return true; };
        link.recording = [this] { return recording; };
        link.send = [this](const char* command, const std::string& argument) {
            sent.push_back(command);
            CommandContext ctx;
            ctx.argument = argument;
            return engine.send(command, ctx);
        };
        link.notice = [this](const QString& t) { notices << t; };
        media = std::make_unique<UnusedMediaModel>(link);
        trash = std::make_unique<SessionTrashModel>(link);
        settle();
    }
    void settle() {
        std::vector<CommandOutcome> out;
        for (int i = 0; i < 64; ++i) {
            out.clear();
            engine.poll(out);
            for (const CommandOutcome& r : out) {
                media->onReply(r);
                trash->onReply(r);
            }
            if (i > 1 && !media->busy() && !trash->busy()) return;
        }
    }
    void scan() {
        media->openDialog();
        settle();
    }
    void list() {
        trash->openWindow();
        settle();
    }
};

int move_restore_empty() {
    Rig r(config(three()));
    r.scan();
    CHECK(r.media->count() == 3 && r.media->tickedCount() == 3);
    CHECK(has(r.media->totalText(), "3 of 3 files ticked: 7.0 MB of 7.0 MB"));
    const auto first = r.media->rows()->index(0);
    CHECK(r.media->rows()->data(first, UnusedMediaRows::PathRole).toString() == "Audio Files/a.wav");
    CHECK(r.media->rows()->data(first, UnusedMediaRows::SizeRole).toString() == "1.0 MB");
    CHECK(!r.media->rows()->data(first, UnusedMediaRows::DateRole).toString().isEmpty());
    r.media->toggle(1);
    CHECK(has(r.media->totalText(), "2 of 3 files ticked: 5.0 MB"));
    r.media->moveTicked();
    r.settle();
    CHECK(r.media->refusal().isEmpty());
    CHECK(has(r.media->result(), "Moved 2 files (5.0 MB)"));
    CHECK(has(r.media->result(), "No disk space is freed"));
    CHECK(r.media->count() == 0);

    r.list();
    CHECK(r.trash->batches().size() == 1);
    CHECK(has(r.trash->totalText(), "2 files in the trash"));
    // The question comes before anything is sent.
    const std::size_t before = r.sent.size();
    r.trash->askEmpty();
    CHECK(r.sent.size() == before);
    CHECK(has(r.trash->confirmText(), "2 files (5.0 MB)"));
    CHECK(has(r.trash->confirmText(), "freed only by this step"));
    CHECK(has(r.trash->confirmText(), "cannot be undone"));
    r.trash->cancelEmpty();
    r.trash->confirmEmpty();   // nothing asked: nothing sent
    CHECK(r.sent.size() == before);

    r.trash->restore(r.trash->batches().first().toMap().value("name").toString());
    r.settle();
    CHECK(r.trash->batches().isEmpty() && r.trash->refusal().isEmpty());

    // A batch made after the question is not purged with it.
    r.scan();
    r.media->setAll(false);
    r.media->toggle(0);
    r.media->moveTicked();
    r.settle();
    r.list();
    r.trash->askEmpty();
    r.scan();
    r.media->setAll(false);
    r.media->toggle(0);
    r.media->moveTicked();
    r.settle();
    r.trash->confirmEmpty();
    r.settle();
    CHECK(r.trash->batches().size() == 1 && r.trash->refusal().isEmpty());
    return 0;
}

int pages_and_overflow() {
    std::vector<UnusedMediaEntry> many;
    const std::string long_name = "Audio Files/" + std::string(80, 'n');
    for (int i = 0; i < 1500; ++i) many.push_back(entry(long_name + std::to_string(i), 10));
    Rig r(config(many));
    r.scan();
    CHECK(r.media->count() == 1500 && r.media->refusal().isEmpty());
    int pages = 0;
    for (const std::string& c : r.sent) pages += c == api::kCommandUnusedMediaPage ? 1 : 0;
    CHECK(pages >= 1);
    CHECK(r.media->overflowText().isEmpty());

    many.clear();
    for (std::size_t i = 0; i < api::kMaxUnusedEntries + 2; ++i) {
        many.push_back(entry("Audio Files/" + std::to_string(i), 1));
    }
    many.push_back(entry("../outside", 1));
    Rig big(config(many));
    big.scan();
    CHECK(big.media->count() == static_cast<int>(api::kMaxUnusedEntries));
    CHECK(has(big.media->overflowText(), "left on disk: 2 files more"));
    CHECK(has(big.media->overflowText(), "1 file with a name"));
    return 0;
}

int refusals() {
    {
        Fake::Config c = config(three());
        c.unused_busy = true;
        Rig r(c);
        r.scan();
        CHECK(has(r.media->refusal(), "saving or closing") && r.media->count() == 0);
    }
    {
        Fake::Config c = config(three());
        c.unused_scan_refusal.reason = UnusedMediaRefusal::UnparsableSession;
        c.unused_scan_refusal.file = "Session File Backups/x.sonora";
        Rig r(c);
        r.scan();
        CHECK(has(r.media->refusal(), "Session File Backups/x.sonora"));
        CHECK(r.media->count() == 0);
    }
    {
        Rig r(config(three()));
        r.scan();
        // A newer scan behind the dialog spends its token.
        r.engine.send(api::kCommandScanUnusedMedia, CommandContext{});
        r.media->moveTicked();
        r.settle();
        // Held, and the list read again under a fresh token.
        CHECK(has(r.media->refusal(), "Scan again") && r.media->count() == 3);
        r.media->rescan();
        r.settle();
        CHECK(r.media->count() == 3 && r.media->refusal().isEmpty());
        r.recording = true;
        r.media->close();
        CHECK(!r.media->openDialog() && !r.media->open());
        CHECK(has(r.notices.last(), "stop recording"));
    }
    {
        Fake::Config c = config(three());
        c.unused_io_fail_path = "Audio Files/b.wav";
        Rig r(c);
        r.scan();
        r.media->moveTicked();
        r.settle();
        CHECK(has(r.media->refusal(), "Audio Files/b.wav"));
        CHECK(has(r.media->refusal(), "after 1 files"));
        CHECK(has(r.media->refusal(), "in Session Trash"));
        CHECK(r.media->result().isEmpty() && r.notices.size() == 1);
        r.list();
        CHECK(r.trash->batches().size() == 1);
    }
    {
        Rig r(config(three()));
        r.scan();
        r.media->moveTicked();
        r.settle();
        r.list();
        r.fake.add_unused_media(entry("Audio Files/a.wav", 5));
        r.trash->restore(r.trash->batches().first().toMap().value("name").toString());
        r.settle();
        CHECK(has(r.trash->refusal(), "already exists at Audio Files/a.wav"));
        CHECK(r.trash->batches().size() == 1);
        r.recording = true;
        r.trash->askEmpty();
        CHECK(r.trash->confirmText().isEmpty() && has(r.trash->refusal(), "recording"));
    }
    return 0;
}

// A purge stopped by the disk, and a lost link: replies the fake cannot make.
int partial_purge() {
    uint64_t seq = 0;
    std::vector<std::string> sent;
    QStringList notices;
    UnusedMediaLink link;
    link.available = [] { return true; };
    link.send = [&](const char* command, const std::string&) {
        sent.push_back(command);
        return ++seq;
    };
    link.notice = [&](const QString& t) { notices << t; };
    SessionTrashModel trash(link);
    trash.openWindow();
    api::TrashList l;
    l.batches.push_back({"2026-12-07-1630", 1, 3, 30});
    CommandOutcome r;
    r.seq = seq;
    r.message = api::encode_trash_list(l);
    trash.onReply(r);
    trash.askEmpty();
    trash.confirmEmpty();
    r.seq = seq;
    r.result = DispatchResult::Failed;
    r.message = api::encode_unused_media_refusal(
        {UnusedMediaRefusal::IoError, "Audio Files/z.wav", "2026-12-07-1630", 2});
    trash.onReply(r);
    CHECK(has(trash.refusal(), "Audio Files/z.wav") && has(trash.refusal(), "stays done"));
    CHECK(notices.size() == 1);
    CHECK(sent.back() == api::kCommandListSessionTrash);   // refreshed
    r.seq = seq;
    r.message = "the connection to the engine was lost before it answered";
    trash.onReply(r);
    CHECK(has(trash.refusal(), "connection") && trash.batches().isEmpty());
    return 0;
}

int which_tracks() {
    namespace m = sonora::model;
    const auto track = [](const std::function<void(m::TrackEdit&)>& fill) {
        auto t = std::make_shared<m::TrackEdit>();
        auto p = std::make_shared<m::Playlist>();
        t->playlists.push_back(p);
        fill(*t);
        return std::shared_ptr<const m::TrackEdit>(t);
    };
    m::EditState e;
    e.tracks.push_back(track([](m::TrackEdit&) {}));
    // A clip only on an alternate playlist still counts.
    e.tracks.push_back(track([](m::TrackEdit& t) {
        auto alt = std::make_shared<m::Playlist>();
        alt->regions.emplace_back();
        t.playlists.push_back(alt);
    }));
    e.tracks.push_back(track([](m::TrackEdit& t) { t.sends.emplace_back(); }));
    e.tracks.push_back(track([](m::TrackEdit& t) {
        t.automation.push_back(std::make_shared<m::AutomationLane>());
    }));
    e.tracks.push_back(track([](m::TrackEdit&) {}));   // armed
    const std::vector<int> rows = unused_track_rows(e, {false, false, false, false, true});
    CHECK(rows == std::vector<int>{0});
    // Offered, but unticked: plug-ins, or the input monitored.
    m::TrackEdit plain;
    CHECK(unused_track_ticked(plain, nullptr));
    m::TrackEdit plugged;
    plugged.inserts.emplace_back();
    CHECK(!unused_track_ticked(plugged, nullptr));
    m::TrackMix monitored;
    monitored.monitor = m::MonitorMode::Input;
    CHECK(!unused_track_ticked(plain, &monitored));
    m::TrackMix automatic;
    CHECK(unused_track_ticked(plain, &automatic));
    return 0;
}

int window(bool with_capability) {
    Fake::Config c = config(three());
    if (!with_capability) c.capabilities.pop_back();
    Fake fake(c);
    ControlAdapter engine(fake);
    std::string err;
    CHECK(engine.connect(err));
    KeyMap map;
    CHECK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err));
    ModelDocument doc(make_empty_session(3, 48000));
    SyntheticPeakSource peaks(48000, 120.0);
    SessionModel session(doc, peaks, true);
    session.setEngineTracks([] { return std::vector<bool>{false, true, false}; }, [] { return 3; });
    KeyRouter router(map, engine.info().implemented_commands,
                     [&engine](const std::string& cmd, const CommandContext& ctx) {
                         return engine.send(cmd, ctx);
                     });
    session.installCommands(router.local());
    router.prepare(qt_device_chords(true));
    ShellModel model(engine, router);

    QQuickView view;
    view.resize(1280, 720);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                               {QStringLiteral("session"), QVariant::fromValue(&session)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    QQuickItem* root = view.rootObject();
    UnusedMediaHost host(root, model, session, router.local());
    model.routeKeysFrom(&view);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    const auto tick = [&model] {
        for (int i = 0; i < 8; ++i) model.tick();
    };
    tick();
    // A dialog takes the keys one turn of the event loop after it is built.
    const auto focused = [root](const char* name) {
        return QTest::qWaitFor([root, name] {
            QQuickItem* item = named(root, QLatin1String(name));
            return item != nullptr && item->hasActiveFocus();
        });
    };

    QQuickItem* file = named(root, QStringLiteral("fileMenu"));
    CHECK(file != nullptr && show_menu(file));
    CHECK((named(root, QStringLiteral("fileRemoveUnusedAudio")) != nullptr) == with_capability);
    CHECK((named(root, QStringLiteral("fileSessionTrash")) != nullptr) == with_capability);
    CHECK(QMetaObject::invokeMethod(file, "close"));

    if (!with_capability) {
        model.invoke(QStringLiteral("session.remove_unused_audio"), -1);
        CHECK(!host.media().open() && !model.textEntry());
        CHECK(!model.notices().filter(QStringLiteral("cannot do it")).isEmpty());
        return 0;
    }

    model.invoke(QStringLiteral("session.remove_unused_audio"), -1);
    tick();
    QQuickItem* box = named(root, QStringLiteral("unusedMediaBox"));
    CHECK(box != nullptr && box->isVisible() && model.textEntry());
    CHECK(box->width() <= view.width() && box->height() <= view.height());
    CHECK(host.media().count() == 3);
    CHECK(focused("unusedMediaList"));
    QTest::keyClick(&view, Qt::Key_Escape);
    CHECK(!host.media().open() && !model.textEntry());

    model.invoke(QStringLiteral("session.remove_unused_audio"), -1);
    tick();
    CHECK(focused("unusedMediaList"));
    QTest::keyClick(&view, Qt::Key_Space);
    CHECK(host.media().tickedCount() == 2);
    QTest::keyClick(&view, Qt::Key_Return);
    tick();
    CHECK(has(host.media().result(), "Moved 2 files"));

    model.invoke(QStringLiteral("window.session_trash"), -1);
    tick();
    CHECK(host.trash().open() && !host.media().open() && model.textEntry());
    CHECK(host.trash().batches().size() == 1);
    CHECK(focused("sessionTrashList"));
    host.trash().askEmpty();
    QTest::keyClick(&view, Qt::Key_Return);
    tick();
    CHECK(host.trash().confirmText().isEmpty() && host.trash().batches().size() == 1);
    QTest::keyClick(&view, Qt::Key_Escape);
    CHECK(!host.trash().open() && !model.textEntry());

    // Tracks: the two that are not armed are asked about, then go as one step.
    const auto tracks = [&session] { return session.controller().snapshot().edit->tracks.size(); };
    model.invoke(QStringLiteral("edit.remove_unused_tracks"), -1);
    QQuickItem* panel = named(root, QStringLiteral("unusedTracksPanel"));
    CHECK(panel != nullptr && panel->isVisible() && model.textEntry());
    CHECK(panel->property("names").toStringList().size() == 2 && tracks() == 3);
    CHECK(panel->property("tickedCount").toInt() == 2);
    CHECK(QMetaObject::invokeMethod(panel, "accept"));
    CHECK(tracks() == 1 && !panel->isVisible() && !model.textEntry());
    model.invoke(QStringLiteral("edit.undo"), -1);
    CHECK(tracks() == 3);
    return 0;
}

// A stale token (a take since the scan) is held and the list read again.
int stale_rescans() {
    Rig r(config(three()));
    r.scan();
    CHECK(r.media->count() == 3);
    CommandContext first;
    first.target = 0;
    r.engine.send("track.toggle_arm", first);
    r.settle();
    CommandContext none;
    r.engine.send("transport.record", none);
    r.settle();
    r.engine.send("transport.stop", none);
    r.settle();
    r.media->moveTicked();
    r.settle();
    CHECK(!r.media->refusal().isEmpty());
    CHECK(r.media->count() == 3);
    CHECK(r.sent.size() >= 2 && r.sent.back() == api::kCommandScanUnusedMedia);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (move_restore_empty() || stale_rescans() || pages_and_overflow() || refusals() || partial_purge() ||
        which_tracks() || window(true) || window(false)) {
        return 1;
    }
    std::printf("ui unused media: ok\n");
    return 0;
}
