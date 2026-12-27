// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Bounce window's result (ADR-0306, protocol 109): how a bounce ended in
// words (bounce_outcome.h, pure), the checks a path passes before the desktop
// is asked to show it (bounce_reveal.h, on a real temporary folder), and the
// window over FakeEngine's wire: a clean bounce shows its full path, Copy and
// Open folder; one with dropouts says so, lists them and is never drawn as OK;
// Stop and discard on dropout reaches the engine only for real time; Bounce
// again re-sends the same options.
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>
#include <string>
#include <vector>

#include "bounce_outcome.h"
#include "bounce_reveal.h"
#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/bounce.h"
#include "sonora/api/bounce_report.h"
#include "sonora/api/bounce_source.h"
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
constexpr int kTracks = 3;
const char* const kFakeFile = "/fake/Sessions/Untitled/Bounced Files/Bounce_01.wav";

std::string text_after(api::BounceState& state, const std::string& rel, const std::string& abs,
                       uint32_t count, std::vector<api::BounceDropout> at, bool stop) {
    std::string text;
    state = api::bounce_finish(rel, abs, count, at, stop, text);
    return text;
}

int outcome_words() {
    api::BounceState st;
    const std::vector<api::BounceDropout> three = {{75ull * kRate, api::BounceDropoutKind::Disk},
                                                   {160ull * kRate, api::BounceDropoutKind::AudioDevice},
                                                   {185ull * kRate, api::BounceDropoutKind::Plugin}};
    // Clean: Saved, the file's name, the absolute path, no dropouts.
    std::string t = text_after(st, "Bounced Files/Mix.wav", "/s/Bounced Files/Mix.wav", 0, {}, false);
    BounceOutcome o = BounceOutcome::from_event(st, t, false, 0, kRate);
    CHECK(o.kind() == BounceOutcome::Kind::Ok && o.title() == QStringLiteral("Saved: Mix.wav"));
    CHECK(o.absolutePath() == QStringLiteral("/s/Bounced Files/Mix.wav") && o.dropoutCount() == 0);
    // An engine without the report: the relative line only, no absolute path.
    o = BounceOutcome::from_event(api::BounceState::Done, "Bounced Files/Mix.wav", false, 0, kRate);
    CHECK(o.kind() == BounceOutcome::Kind::RelativeOnly && o.absolutePath().isEmpty());
    // Dropouts: the count in the title, the kind words, never "ok".
    t = text_after(st, "Bounced Files/Mix.wav", "/s/Bounced Files/Mix.wav", 3, three, false);
    o = BounceOutcome::from_event(st, t, false, 0, kRate);
    CHECK(st == api::BounceState::FinishedWithDropouts && o.kind() == BounceOutcome::Kind::Dropouts);
    CHECK(o.title() == QStringLiteral("Saved with 3 dropouts: the audio may be cut at these points."));
    const QVariantList chips = o.dropouts();
    CHECK(chips.size() == 3);
    CHECK(chips[0].toMap()["text"].toString() == QStringLiteral("01:15 disk"));
    CHECK(chips[1].toMap()["text"].toString() == QStringLiteral("02:40 audio device"));
    CHECK(chips[2].toMap()["text"].toString() == QStringLiteral("03:05 plug-in"));
    CHECK(o.notice() == QStringLiteral("Bounce saved with 3 dropouts: not a clean file."));
    // One dropout is singular; a list cut short says how many are shown.
    t = text_after(st, "Bounced Files/Mix.wav", "/s/Bounced Files/Mix.wav", 1, {three[0]}, false);
    CHECK(BounceOutcome::from_event(st, t, false, 0, kRate).title().startsWith(QStringLiteral("Saved with 1 dropout:")));
    std::vector<api::BounceDropout> many(256, three[0]);
    t = text_after(st, "Bounced Files/Mix.wav", "/s/Bounced Files/Mix.wav", 1340, many, false);
    o = BounceOutcome::from_event(st, t, false, 0, kRate);
    CHECK(o.dropoutCount() == 1340 && o.listNote() == QStringLiteral("Showing the first 256 of 1 340 positions."));
    // Stopped on the first dropout: Failed, its time, no path.
    t = text_after(st, "Bounced Files/Mix.wav", "/s/x.wav", 3, three, true);
    o = BounceOutcome::from_event(st, t, false, 0, kRate);
    CHECK(st == api::BounceState::Failed && o.kind() == BounceOutcome::Kind::Stopped);
    CHECK(o.title() == QStringLiteral("Bounce stopped at 01:15: the audio dropped out. Nothing was kept."));
    CHECK(o.absolutePath().isEmpty());
    // A report this version cannot read, on a file that was written, is never OK.
    o = BounceOutcome::from_event(api::BounceState::Done, "Bounced Files/Mix.wav\ndropouts=x", false, 0, kRate);
    CHECK(o.kind() == BounceOutcome::Kind::Unreadable);
    CHECK(o.title().contains(QStringLiteral("may have gaps")));
    // Done that contradicts itself (dropouts counted) is a dropout result.
    o = BounceOutcome::from_event(api::BounceState::Done,
                                  "Bounced Files/Mix.wav\ndropouts=2 path=/s/Bounced Files/Mix.wav", false, 0, kRate);
    CHECK(o.kind() == BounceOutcome::Kind::Dropouts && o.dropoutCount() == 2);
    // Stems, cancelled, failed.
    o = BounceOutcome::from_event(api::BounceState::Done, "Bounced Files/Mix Stems", true, 3, kRate);
    CHECK(o.kind() == BounceOutcome::Kind::Stems && o.title() == QStringLiteral("3 files saved in Mix Stems"));
    o = BounceOutcome::from_event(api::BounceState::Cancelled, "cancelled", false, 0, kRate);
    CHECK(o.title() == QStringLiteral("Bounce cancelled. Nothing was kept."));
    o = BounceOutcome::from_event(api::BounceState::Failed, "disk full", false, 0, kRate);
    CHECK(o.kind() == BounceOutcome::Kind::Failed && o.title() == QStringLiteral("Bounce failed: disk full"));
    CHECK(BounceOutcome::kindName(static_cast<api::BounceDropoutKind>(9)) == QStringLiteral("audio"));
    CHECK(BounceOutcome::timeText(3700ull * kRate, kRate) == QStringLiteral("1:01:40"));
    return 0;
}

int reveal_checks() {
    QTemporaryDir session;
    QTemporaryDir elsewhere;
    CHECK(session.isValid() && elsewhere.isValid());
    const QString root = session.path();
    CHECK(QDir(root).mkpath(QStringLiteral("Bounced Files")));
    const QString folder = root + QStringLiteral("/Bounced Files");
    const QString file = folder + QStringLiteral("/Mix.wav");
    QFile f(file);
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("x");
    f.close();

    RevealCheck c = check_reveal(root, folder, RevealWhat::Folder);
    CHECK(c.ok && c.path == QFileInfo(folder).canonicalFilePath());
    CHECK(check_reveal(root, file, RevealWhat::File).ok);
    // Refused: empty, relative, missing, the wrong kind, no session folder.
    CHECK(!check_reveal(root, QString(), RevealWhat::Folder).ok);
    CHECK(!check_reveal(root, QStringLiteral("Bounced Files"), RevealWhat::Folder).ok);
    CHECK(check_reveal(root, root + QStringLiteral("/nope"), RevealWhat::Folder).why.contains(QStringLiteral("does not exist")));
    CHECK(check_reveal(root, file, RevealWhat::Folder).why.contains(QStringLiteral("not a folder")));
    CHECK(check_reveal(root, folder, RevealWhat::File).why.contains(QStringLiteral("not a file")));
    CHECK(!check_reveal(QString(), folder, RevealWhat::Folder).ok);
    // Outside the session, a parent step, and a symlink out.
    CHECK(check_reveal(root, elsewhere.path(), RevealWhat::Folder).why.contains(QStringLiteral("outside")));
    CHECK(check_reveal(root, folder + QStringLiteral("/../../") + QFileInfo(elsewhere.path()).fileName(),
                       RevealWhat::Folder).why.contains(QStringLiteral("up out")));
    CHECK(QFile::link(elsewhere.path(), folder + QStringLiteral("/escape")));
    CHECK(check_reveal(root, folder + QStringLiteral("/escape"), RevealWhat::Folder).why.contains(QStringLiteral("outside")));
    // A sibling whose name starts with the session's is not inside it.
    CHECK(QDir().mkpath(root + QStringLiteral("-other")));
    CHECK(!check_reveal(root, root + QStringLiteral("-other"), RevealWhat::Folder).ok);
    QDir(root + QStringLiteral("-other")).removeRecursively();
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

bool shown(QQuickItem* win, const char* name) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    return item != nullptr && item->isVisible();
}

QString text_of(QQuickItem* win, const char* name) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    return item != nullptr ? item->property("text").toString() : QStringLiteral("<none>");
}

QColor colour_of(QQuickItem* win, const char* name) {
    QQuickItem* item = named(win, QString::fromLatin1(name));
    return item != nullptr ? item->property("color").value<QColor>() : QColor();
}

struct Rig {
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(kTracks, kRate)};
    SyntheticPeakSource peaks{kRate, 120.0};
    SessionModel session{doc, peaks, true};
    std::string sent;
    int sends = 0;
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         if (c == "mix.bounce") {
                             sent = ctx.argument;
                             ++sends;
                         }
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    QTemporaryDir dir;
    QQuickView view;

    static api::testing::FakeEngine::Config config(bool dropouts) {
        api::testing::FakeEngine::Config c;
        c.tracks = kTracks;
        c.folder = api::testing::FakeEngine::kFakeSessionDir;
        c.capabilities = {api::kCapabilityBounce, api::kCapabilityBounceSource, api::kCapabilityBounceRange};
        if (dropouts) c.capabilities.push_back(api::kCapabilityBounceDropouts);
        return c;
    }
    explicit Rig(bool dropouts) : fake(config(dropouts)) {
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
            view.resize(1280, 1700);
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
    // Bounce to its end, leaving the result up.
    void run(QQuickItem* win) {
        press(win, "bounceStart");
        for (int i = 0; i < 8; ++i) shell.tick();
        QCoreApplication::processEvents();
    }
    api::BounceOptions parsed() const {
        api::BounceOptions o;
        std::string why;
        api::parse_bounce_argument(sent, o, why);
        return o;
    }
};

int clean_bounce_shows_its_path() {
    Rig r(true);
    CHECK(r.start());
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    CHECK(!shown(win, "bounceResult"));
    r.run(win);
    CHECK(r.shell.bounceResultKind() == QStringLiteral("ok"));
    CHECK(text_of(win, "bounceResult") == QStringLiteral("Saved: Bounce_01.wav"));
    CHECK(text_of(win, "bounceResultPath") == QString::fromLatin1(kFakeFile));
    CHECK(shown(win, "bounceCopyPath") && shown(win, "bounceOpenFolder") && shown(win, "bounceOpenFile"));
    CHECK(!shown(win, "bounceDropoutList") && !shown(win, "bounceAgain"));
    // The old summary named a folder nobody could find: now the folder's path.
    CHECK(r.shell.bounceFilesFolder().endsWith(QStringLiteral("Bounced Files")));
    // Copy puts the full path on the clipboard and says so, held.
    QGuiApplication::clipboard()->setText(QString());
    press(win, "bounceCopyPath");
    CHECK(QGuiApplication::clipboard()->text() == QString::fromLatin1(kFakeFile));
    CHECK(text_of(win, "bounceCopyPath") == QStringLiteral("Copied"));
    // The fake's folder is not on this disk: the refusal is held, nothing opens.
    press(win, "bounceOpenFolder");
    CHECK(text_of(win, "bounceOpenNote").contains(QStringLiteral("does not exist")));
    press(win, "bounceDismiss");
    CHECK(!shown(win, "bounceResult") && r.shell.bounceResultKind().isEmpty());
    return 0;
}

int the_measure_is_shown() {
    Rig r(true);
    CHECK(r.start());
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    // An engine that measured nothing: no line rather than zeros.
    r.run(win);
    CHECK(!shown(win, "bounceMeasure") && !shown(win, "bounceShort"));
    press(win, "bounceDismiss");

    api::BounceMeasure m;
    m.present = true;
    m.lufs = -900;
    m.true_peak = -304;
    m.gain = 325;
    r.fake.set_bounce_measure(m);
    r.run(win);
    CHECK(text_of(win, "bounceMeasure") == QStringLiteral("-9.0 LUFS, true peak -3.0 dBTP, gain +3.3 dB"));
    CHECK(shown(win, "bounceMeasure") && !shown(win, "bounceShort"));
    press(win, "bounceDismiss");

    // The ceiling won over the target: said, with by how much.
    m.lufs = -1150;
    m.true_peak = -100;
    m.short_by = 250;
    r.fake.set_bounce_measure(m);
    r.run(win);
    CHECK(shown(win, "bounceShort"));
    CHECK(text_of(win, "bounceShort").startsWith(QStringLiteral("Target not reached: 2.5 dB below -9.0 LUFS.")));
    CHECK(r.shell.notices().last().contains(QStringLiteral("2.5 dB below the loudness target")));
    return 0;
}

int dropouts_are_never_ok() {
    Rig r(true);
    CHECK(r.start());
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    r.run(win);
    const QColor ok_colour = colour_of(win, "bounceResult");
    press(win, "bounceDismiss");

    r.fake.set_bounce_dropouts(3, {{75ull * kRate, api::BounceDropoutKind::Disk},
                                   {160ull * kRate, api::BounceDropoutKind::AudioDevice},
                                   {185ull * kRate, api::BounceDropoutKind::Plugin}});
    press(win, "bounceRealTime");
    r.run(win);
    CHECK(r.shell.bounceState() == static_cast<int>(api::BounceState::FinishedWithDropouts));
    CHECK(r.shell.bounceResultKind() == QStringLiteral("dropouts"));
    CHECK(text_of(win, "bounceResult").startsWith(QStringLiteral("Saved with 3 dropouts")));
    CHECK(colour_of(win, "bounceResult") != ok_colour);
    CHECK(text_of(win, "bounceDropoutNote") == QStringLiteral("This file is not a clean bounce."));
    CHECK(shown(win, "bounceDropoutList") && shown(win, "bounceDropoutChip_2") && !shown(win, "bounceDropoutChip_3"));
    CHECK(text_of(win, "bounceDropoutHint").contains(QStringLiteral("try Offline")));
    CHECK(text_of(win, "bounceResultPath") == QString::fromLatin1(kFakeFile));
    CHECK(shown(win, "bounceAgain") && shown(win, "bounceCopyPath"));
    // The footer notice holds it too, in the same words as the caution.
    CHECK(r.shell.notices().last() == QStringLiteral("Bounce saved with 3 dropouts: not a clean file."));

    // Bounce again re-sends the same options and name.
    const std::string first = r.sent;
    const int sends = r.sends;
    press(win, "bounceAgain");
    CHECK(r.sends == sends + 1 && r.sent == first);
    for (int i = 0; i < 8; ++i) r.shell.tick();
    CHECK(r.shell.bounceResultKind() == QStringLiteral("dropouts"));

    // Stop and discard on dropout: real time only, the file is not kept.
    r.shell.setBounceStopOnDropout(true);
    press(win, "bounceDismiss");
    r.run(win);
    CHECK(r.fake.last_bounce().stop_on_dropout && r.parsed().stop_on_dropout);
    CHECK(r.shell.bounceResultKind() == QStringLiteral("stopped"));
    CHECK(text_of(win, "bounceResult") ==
          QStringLiteral("Bounce stopped at 01:15: the audio dropped out. Nothing was kept."));
    CHECK(!shown(win, "bounceResultPath") && !shown(win, "bounceOpenFolder") && !shown(win, "bounceOpenFile"));
    CHECK(shown(win, "bounceAgain"));
    press(win, "bounceDismiss");
    // Offline cannot drop out: the word is not sent with it.
    press(win, "bounceOffline");
    r.run(win);
    CHECK(!r.parsed().stop_on_dropout && r.parsed().mode == api::BounceMode::Offline);
    press(win, "bounceDismiss");

    // Per-session state: the choice is off again when the window opens.
    CHECK(r.shell.bounceStopOnDropout());
    r.close();
    win = r.open();
    CHECK(win != nullptr && !r.shell.bounceStopOnDropout());
    return 0;
}

int an_engine_without_the_report() {
    Rig r(false);
    CHECK(r.start());
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    press(win, "bounceRealTime");
    // The option is not offered where the engine would refuse the word.
    CHECK(!shown(win, "bounceStopOnDropout"));
    r.shell.setBounceStopOnDropout(true);
    r.run(win);
    CHECK(r.sent.find("stop_on_dropout") == std::string::npos);
    CHECK(r.shell.bounceResultKind() == QStringLiteral("relative"));
    CHECK(text_of(win, "bounceResult") == QStringLiteral("Saved: Bounce_01.wav"));
    CHECK(!shown(win, "bounceResultPath") && !shown(win, "bounceOpenFolder") && !shown(win, "bounceOpenFile"));
    CHECK(shown(win, "bounceDismiss"));
    return 0;
}

int the_option_follows_real_time() {
    Rig r(true);
    CHECK(r.start());
    QQuickItem* win = r.open();
    CHECK(win != nullptr);
    CHECK(!shown(win, "bounceStopOnDropout"));
    press(win, "bounceRealTime");
    CHECK(shown(win, "bounceStopOnDropout") && !r.shell.bounceStopOnDropout());
    return 0;
}

int revealing_through_the_shell() {
    Rig r(true);
    CHECK(r.start());
    QTemporaryDir session;
    QTemporaryDir elsewhere;
    CHECK(session.isValid() && elsewhere.isValid());
    const QString folder = session.path() + QStringLiteral("/Bounced Files");
    CHECK(QDir().mkpath(folder));
    QFile f(folder + QStringLiteral("/Mix.wav"));
    CHECK(f.open(QIODevice::WriteOnly));
    f.close();
    r.shell.setSessionRoot(session.path());
    QStringList opened, shown_files;
    bool has_manager = true;
    bool has_selector = false;
    r.shell.setFileManager(
        [&](const QString& p) { if (has_manager) opened << p; return has_manager; },
        [&](const QString& p) { if (has_selector) shown_files << p; return has_selector; });

    // A folder in the session opens, by its canonical path, and says nothing.
    CHECK(r.shell.revealPath(folder));
    CHECK(opened == QStringList{QFileInfo(folder).canonicalFilePath()} && r.shell.bounceOpenNote().isEmpty());
    // Refused: outside the session, a file, missing, empty.
    opened.clear();
    CHECK(!r.shell.revealPath(elsewhere.path()) && r.shell.bounceOpenNote().contains(QStringLiteral("outside")));
    CHECK(!r.shell.revealPath(folder + QStringLiteral("/Mix.wav")) &&
          r.shell.bounceOpenNote().contains(QStringLiteral("not a folder")));
    CHECK(!r.shell.revealPath(folder + QStringLiteral("/gone")));
    CHECK(!r.shell.revealPath(QString()));
    CHECK(opened.isEmpty());
    // No file manager: the path stays visible, copied, and the note says so.
    has_manager = false;
    QGuiApplication::clipboard()->setText(QString());
    CHECK(!r.shell.revealPath(folder));
    CHECK(r.shell.bounceOpenNote() == QStringLiteral("No file manager on this system. Path copied."));
    CHECK(QGuiApplication::clipboard()->text() == QFileInfo(folder).canonicalFilePath() && r.shell.bounceCopied());
    // Open file: selected where the desktop can, else its folder, else the note.
    has_manager = true;
    has_selector = true;
    CHECK(r.shell.revealFile(folder + QStringLiteral("/Mix.wav")) && shown_files.size() == 1 && opened.isEmpty());
    has_selector = false;
    CHECK(r.shell.revealFile(folder + QStringLiteral("/Mix.wav")) && opened.size() == 1);
    CHECK(r.shell.bounceOpenNote() == QStringLiteral("Opened the folder: the file is in it."));
    CHECK(!r.shell.revealFile(folder));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (outcome_words()) return 1;
    if (reveal_checks()) return 1;
    if (clean_bounce_shows_its_path()) return 1;
    if (the_measure_is_shown()) return 1;
    if (dropouts_are_never_ok()) return 1;
    if (an_engine_without_the_report()) return 1;
    if (the_option_follows_real_time()) return 1;
    if (revealing_through_the_shell()) return 1;
    std::printf("ui bounce result: ok\n");
    return 0;
}
