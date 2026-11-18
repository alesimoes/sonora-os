// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Open dashboard's rows: a saved session is listed with its sample rate,
// track count and date, a session whose audio is gone says how many files,
// an unreadable file is listed with the reason instead of vanishing, and
// "remove from list" hides the row without touching the folder.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QVariantMap>
#include <cstdio>
#include <string>

#include "open_dashboard_fixture.h"
#include "peak_source.h"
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

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (a_row_carries_rate_tracks_date_and_missing_audio() != 0) return 1;
    if (an_unreadable_file_is_listed_with_its_reason() != 0) return 1;
    if (remove_from_list_hides_the_row_and_keeps_the_folder() != 0) return 1;
    std::printf("open dashboard: ok\n");
    return 0;
}
