// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Open dashboard's rows: a saved session is listed with its sample rate,
// track count and date, a session whose audio is gone says how many files,
// an unreadable file is listed with the reason instead of vanishing, and
// "remove from list" hides the row without touching the folder.
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantMap>
#include <cstdio>
#include <string>
#include <vector>

#include "open_dashboard_fixture.h"
#include "peak_source.h"
#include "session_files.h"
#include "session_listing.h"
#include "session_model.h"
#include "timeline_document.h"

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

QVariantMap row(const SessionModel& s, const QString& name) {
    for (const QVariant& v : s.sessionList()) {
        if (v.toMap().value(QStringLiteral("name")).toString() == name) return v.toMap();
    }
    return {};
}

int a_row_carries_rate_tracks_date_and_missing_audio() {
    QTemporaryDir dir;
    const QString file = ui::testing::save_listed_session(dir.path(), "Gone", 44100, 3, true);
    CHECK(!file.isEmpty());
    const SessionSummary s = summarize_session(file);
    CHECK(s.problem.isEmpty());
    CHECK(s.sample_rate == 44100);
    CHECK(s.tracks == 3);
    CHECK(s.modified.isValid());
    // The audio file was never written: one source is missing.
    CHECK(s.missing_files == 1);

    CHECK(QDir(QFileInfo(file).absolutePath()).mkpath(QStringLiteral("Audio Files")));
    QFile wav(QFileInfo(file).absolutePath() + QStringLiteral("/Audio Files/take.wav"));
    CHECK(wav.open(QIODevice::WriteOnly) && wav.write("RIFF") == 4);
    wav.close();
    CHECK(summarize_session(file).missing_files == 0);

    // The model hands the dashboard the same facts.
    ModelDocument doc(make_empty_session(1, 48000));
    SyntheticPeakSource peaks(48000, 120.0);
    SessionModel list(doc, peaks, true);
    list.setSessionsDir(dir.path());
    const QVariantMap m = row(list, QStringLiteral("Gone"));
    CHECK(m.value(QStringLiteral("rate")).toInt() == 44100);
    CHECK(m.value(QStringLiteral("tracks")).toInt() == 3);
    CHECK(m.value(QStringLiteral("missing")).toInt() == 0);
    CHECK(!m.value(QStringLiteral("date")).toString().isEmpty());
    CHECK(m.value(QStringLiteral("folder")).toString() == QFileInfo(file).absolutePath());
    return 0;
}

int an_unreadable_file_is_listed_with_its_reason() {
    QTemporaryDir dir;
    const QDir root(dir.path());
    CHECK(root.mkpath(QStringLiteral("Broken")));
    QFile f(root.filePath(QStringLiteral("Broken/Broken.sonora")));
    CHECK(f.open(QIODevice::WriteOnly) && f.write("not a session") > 0);
    f.close();
    ModelDocument doc(make_empty_session(1, 48000));
    SyntheticPeakSource peaks(48000, 120.0);
    SessionModel list(doc, peaks, true);
    list.setSessionsDir(dir.path());
    const QVariantMap m = row(list, QStringLiteral("Broken"));
    CHECK(!m.isEmpty());
    CHECK(m.value(QStringLiteral("problem")).toString().startsWith(QStringLiteral("cannot be read")));
    CHECK(m.value(QStringLiteral("tracks")).toInt() == -1);
    return 0;
}

int remove_from_list_hides_the_row_and_keeps_the_folder() {
    QTemporaryDir dir;
    const QString keep = ui::testing::save_listed_session(dir.path(), "Keep", 48000, 2, false);
    const QString drop = ui::testing::save_listed_session(dir.path(), "Drop", 48000, 2, false);
    CHECK(!keep.isEmpty() && !drop.isEmpty());
    ModelDocument doc(make_empty_session(1, 48000));
    SyntheticPeakSource peaks(48000, 120.0);
    SessionModel list(doc, peaks, true);
    list.setSessionsDir(dir.path());
    CHECK(list.sessionList().size() == 2);
    CHECK(list.removeFromSessionList(drop));
    CHECK(list.sessionList().size() == 1);
    CHECK(row(list, QStringLiteral("Drop")).isEmpty());
    CHECK(QFileInfo(drop).isFile());
    // Saving it again brings it back.
    CHECK(unhide_session(dir.path(), drop));
    CHECK(list.sessionList().size() == 2);
    return 0;
}

bool keep_copy(const QString& file, const QString& as) {
    return QDir().mkpath(QFileInfo(as).absolutePath()) && QFile::copy(file, as);
}

// A session on another disk: not in the sessions folder, in the list once opened.
int a_session_from_elsewhere_stays_in_the_list() {
    QTemporaryDir dir, stick;
    const QString away = ui::testing::save_listed_session(stick.path(), "Away", 48000, 2, false);
    CHECK(!away.isEmpty());
    ModelDocument doc(make_empty_session(1, 48000));
    SyntheticPeakSource peaks(48000, 120.0);
    SessionModel list(doc, peaks, true);
    list.setSessionsDir(dir.path());
    CHECK(list.sessionList().isEmpty());
    CHECK(list.sessionFileOfUrl(QUrl::fromLocalFile(away)) == away);
    CHECK(list.openSession(away, false));
    CHECK(list.sessionList().size() == 1);
    CHECK(row(list, QStringLiteral("Away")).value(QStringLiteral("current")).toBool());
    // Once, however often; and only once when its folder is listed too.
    CHECK(list.openSession(away, true) && recent_sessions(dir.path()).size() == 1);
    list.setSessionsDir(stick.path());
    CHECK(remember_recent_session(stick.path(), away) && list.sessionList().size() == 1);
    // The stick is out: not in the list, back when the file is.
    list.setSessionsDir(dir.path());
    CHECK(QFile::rename(away, away + QStringLiteral(".out")));
    CHECK(list.sessionList().isEmpty());
    CHECK(QFile::rename(away + QStringLiteral(".out"), away) && list.sessionList().size() == 1);
    // One of the sessions folder's own needs no remembering.
    const QString home = ui::testing::save_listed_session(dir.path(), "Home", 48000, 2, false);
    CHECK(list.openSession(home, true) && recent_sessions(dir.path()).size() == 1);
    return 0;
}

int versions_lists_the_files_and_backups_newest_first() {
    QTemporaryDir dir;
    const QString file = ui::testing::save_listed_session(dir.path(), "Mix", 48000, 2, false);
    CHECK(!file.isEmpty());
    const QString folder = QFileInfo(file).absolutePath();
    const QString backups = folder + QStringLiteral("/Session File Backups/");
    const QString older = backups + QStringLiteral("Mix.20260101-080000.sonora");
    const QString newer = backups + QStringLiteral("Mix.20260301-080000-2.sonora");
    CHECK(keep_copy(file, older) && keep_copy(file, newer));
    CHECK(keep_copy(file, folder + QStringLiteral("/Mix alt.sonora")));
    // The live autosave, no newer than the file: not a version of its own.
    CHECK(keep_copy(file, backups + QStringLiteral("Mix.autosave.sonora")));

    const std::vector<SessionVersion> v = list_session_versions(file);
    CHECK(v.size() == 4);
    CHECK(v[0].file == file && !v[0].restore);
    CHECK(v[1].file.endsWith(QStringLiteral("Mix alt.sonora")));
    CHECK(v[2].file == newer && v[3].file == older);
    CHECK(v[3].modified.toUTC().toString(QStringLiteral("yyyyMMdd-HHmmss")) == QStringLiteral("20260101-080000"));

    ModelDocument doc(make_empty_session(1, 48000));
    doc.set_saver(ui::testing::engine_saver());
    SyntheticPeakSource peaks(48000, 120.0);
    SessionModel s(doc, peaks, true);
    s.setSessionsDir(dir.path());
    CHECK(s.sessionVersions(file).size() == 4);
    QString last;
    QObject::connect(&s, &SessionModel::lastSessionChanged, [&last](const QString& f) { last = f; });
    CHECK(s.openVersion(older, false, false) && s.sessionFile() == older);
    // A backup opened is not the session to come back to, nor saved over.
    CHECK(last.isEmpty() && recent_sessions(dir.path()).isEmpty());
    std::string why;
    CHECK(s.controller().set_gain(0, -3.0f, why));
    CHECK(!s.saveSession(why) && why.find("Save As") != std::string::npos);
    CHECK(s.openSession(file, true) && last == file);
    return 0;
}

bool written_at(const QString& file, const QDateTime& at) {
    QFile f(file);
    return f.open(QIODevice::ReadWrite) && f.setFileTime(at, QFileDevice::FileModificationTime);
}

// 2026-12-25: an autosave from before the last save declared the higher
// generation. The engine opens the file then, so the list must not offer it.
int an_autosave_written_before_the_file_is_not_offered_as_newer() {
    QTemporaryDir dir;
    const QString file = ui::testing::save_listed_session(dir.path(), "Mix", 48000, 2, false);
    CHECK(!file.isEmpty());
    std::string bytes, why;
    model::Loaded loaded;
    CHECK(read_session_file(file, bytes, loaded, why));
    const QString autosave = autosave_file_of(file);
    CHECK(QDir().mkpath(QFileInfo(autosave).absolutePath()));
    QFile out(autosave);
    CHECK(out.open(QIODevice::WriteOnly));
    std::string ahead;
    CHECK(model::serialize(loaded.snapshot, model::WriteInfo{"test", loaded.save_generation + 1}, ahead, why));
    CHECK(out.write(ahead.data(), static_cast<qint64>(ahead.size())) == static_cast<qint64>(ahead.size()));
    out.close();

    const QDateTime saved = QFileInfo(file).lastModified();
    CHECK(written_at(autosave, saved.addSecs(60)));
    CHECK(list_session_versions(file).size() == 2 && list_session_versions(file)[1].restore);
    CHECK(written_at(autosave, saved.addSecs(-720)));
    CHECK(list_session_versions(file).size() == 1);
    CHECK(QFileInfo(autosave).isFile());
    return 0;
}

int a_folder_means_its_session() {
    QTemporaryDir dir;
    const QString file = ui::testing::save_listed_session(dir.path(), "Mix", 48000, 2, false);
    const QString folder = QFileInfo(file).absolutePath();
    CHECK(session_file_in(file) == file && session_file_in(folder) == file);
    const QString alone = dir.filePath(QStringLiteral("Other/Song.sonora"));
    CHECK(keep_copy(file, alone));
    CHECK(session_file_in(QFileInfo(alone).absolutePath()) == alone);
    // Two to choose from: not guessed.
    CHECK(keep_copy(file, dir.filePath(QStringLiteral("Other/Song 2.sonora"))));
    CHECK(session_file_in(QFileInfo(alone).absolutePath()) == QFileInfo(alone).absolutePath());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (a_row_carries_rate_tracks_date_and_missing_audio() != 0) return 1;
    if (an_unreadable_file_is_listed_with_its_reason() != 0) return 1;
    if (remove_from_list_hides_the_row_and_keeps_the_folder() != 0) return 1;
    if (a_session_from_elsewhere_stays_in_the_list() != 0) return 1;
    if (versions_lists_the_files_and_backups_newest_first() != 0) return 1;
    if (an_autosave_written_before_the_file_is_not_offered_as_newer() != 0) return 1;
    if (a_folder_means_its_session() != 0) return 1;
    std::printf("open dashboard: ok\n");
    return 0;
}
