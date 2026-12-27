// SPDX-License-Identifier: GPL-3.0-or-later
//
// An untitled session nobody saved, after a crash: File > Open lists it for
// its autosave even with no take in it, opening it brings the autosave back
// as unsaved work, and the launch offers it once until it is dismissed.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QStringList>
#include <QTemporaryDir>
#include <cstdio>
#include <string>

#include "engine_saver.h"
#include "peak_source.h"
#include "session_model.h"
#include "sonora/model/session_file.h"
#include "timeline_document.h"
#include "unsaved_offer.h"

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

constexpr uint32_t kRate = 48000;

bool write_file(const QString& path, const std::string& bytes) {
    QFile f(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && f.open(QIODevice::WriteOnly) &&
           f.write(bytes.data(), static_cast<qint64>(bytes.size())) == static_cast<qint64>(bytes.size());
}

// What the engine leaves of an untitled session of `tracks` tracks: its folder.
QString leave_autosave(const QTemporaryDir& dir, const QString& name, uint32_t tracks) {
    model::Snapshot s = make_empty_session(tracks, kRate);
    s.settings.name = name.toStdString();
    std::string bytes, error;
    if (!model::serialize(s, model::WriteInfo{"test", 1}, bytes, error)) return {};
    const QString folder = dir.filePath(name);
    const QString file = folder + QStringLiteral("/Session File Backups/") + name + QStringLiteral(".autosave.sonora");
    return write_file(file, bytes) ? folder : QString();
}

struct MemoryOffers final : DismissedOffers {
    QStringList keys;
    bool holds(const QString& k) const override { return keys.contains(k); }
    void add(const QString& k) override { keys << k; }
};

struct Rig {
    QTemporaryDir dir;
    ModelDocument doc{make_empty_session(2, kRate)};
    SyntheticPeakSource peaks{kRate, 120.0};
    SessionModel session{doc, peaks, true};
    MemoryOffers dismissed;
    Rig() {
        doc.set_saver(ui::testing::engine_saver());
        session.setSessionsDir(dir.path());
    }
};

int the_autosave_comes_back_as_unsaved_work() {
    Rig r;
    const QString folder = leave_autosave(r.dir, QStringLiteral("Untitled 3"), 5);
    CHECK(!folder.isEmpty());
    const QVariantList listed = r.session.unsavedRecordingList();
    CHECK(listed.size() == 1);
    CHECK(!listed[0].toMap().value(QStringLiteral("autosave")).toString().isEmpty());

    CHECK(r.session.openRecording(folder, false));
    CHECK(r.doc.snapshot().edit->tracks.size() == 5);
    // In no session file yet: closing or opening another has to ask.
    CHECK(r.session.sessionFile().isEmpty() && r.session.dirty());
    r.session.setEngineFolder(folder, true);
    std::string why;
    CHECK(r.session.saveSession(why));
    CHECK(r.session.sessionFile() == folder + QStringLiteral("/Untitled 3.sonora") && !r.session.dirty());
    CHECK(r.session.unsavedRecordingList().isEmpty());
    return 0;
}

int an_unreadable_autosave_still_gives_the_takes() {
    Rig r;
    const QString folder = r.dir.filePath(QStringLiteral("Untitled"));
    CHECK(write_file(folder + QStringLiteral("/Session File Backups/Untitled.autosave.sonora"), "{ torn"));
    QString held;
    QObject::connect(&r.session, &SessionModel::openNotice, [&held](const QString& t) { held = t; });
    CHECK(r.session.openRecording(folder, false));
    CHECK(r.doc.snapshot().edit->tracks.size() == 2 && !r.session.dirty());
    CHECK(held.contains(QStringLiteral("cannot be read")));
    return 0;
}

int the_launch_offers_it_once() {
    Rig r;
    UnsavedOffer offer(r.session, r.dismissed);
    offer.look();
    CHECK(offer.text().isEmpty());
    const QString folder = leave_autosave(r.dir, QStringLiteral("Untitled 3"), 5);
    CHECK(!folder.isEmpty());
    offer.look();
    CHECK(offer.text().startsWith(QStringLiteral("Untitled 3 was never saved")));

    // The edits here are not dropped for it, and the refusal is held.
    std::string why;
    CHECK(r.session.controller().set_gain(0, -3.0f, why));
    CHECK(r.session.dirty());
    offer.recover();
    CHECK(offer.problem().contains(QStringLiteral("unsaved edits")) && !offer.text().isEmpty());
    CHECK(r.doc.snapshot().edit->tracks.size() == 2);

    offer.dismiss();
    CHECK(offer.text().isEmpty() && offer.problem().isEmpty());
    offer.look();
    CHECK(offer.text().isEmpty());
    // Dismissed is not forgotten: File > Open has it.
    CHECK(r.session.unsavedRecordingList().size() == 1);

    // Another one, in a window with nothing to lose.
    Rig clean;
    CHECK(!leave_autosave(clean.dir, QStringLiteral("Untitled 4"), 6).isEmpty());
    UnsavedOffer again(clean.session, clean.dismissed);
    again.look();
    again.recover();
    CHECK(again.text().isEmpty() && again.problem().isEmpty());
    CHECK(clean.doc.snapshot().edit->tracks.size() == 6 && clean.session.dirty());
    return 0;
}

int the_open_one_is_not_offered() {
    Rig r;
    const QString folder = leave_autosave(r.dir, QStringLiteral("Untitled"), 3);
    CHECK(!folder.isEmpty());
    UnsavedOffer offer(r.session, r.dismissed);
    offer.look();
    CHECK(!offer.text().isEmpty());
    r.session.setEngineFolder(folder, true);
    CHECK(offer.text().isEmpty());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (the_autosave_comes_back_as_unsaved_work() != 0) return 1;
    if (an_unreadable_autosave_still_gives_the_takes() != 0) return 1;
    if (the_launch_offers_it_once() != 0) return 1;
    if (the_open_one_is_not_offered() != 0) return 1;
    std::printf("unsaved offer: ok\n");
    return 0;
}
