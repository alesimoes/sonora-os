// SPDX-License-Identifier: GPL-3.0-or-later
//
// The notification feed behind the toasts and the bell: info expires,
// warnings and errors stay until dismissed, duplicates coalesce with a
// count, and a held notice is dismissed by its owner, not by the feed.
// The clock is stepped; nothing waits.
#include <cstdio>

#include <QCoreApplication>

#include "notification_feed.h"

using namespace sonora::ui;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

static QVariantMap at(const QVariantList& l, int i) { return l.value(i).toMap(); }

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    qint64 now = 1000;
    auto make = [&now](NotificationFeed& f) { f.setClock([&now] { return now; }); };

    // --- info is transient: gone after kInfoMs, into the recent list ---
    {
        NotificationFeed f;
        make(f);
        f.post(QStringLiteral("Saved"));
        CHECK(f.toasts().size() == 1 && f.heldCount() == 0);
        CHECK(at(f.toasts(), 0).value("transient").toBool());
        now += NotificationFeed::kInfoMs - 1;
        f.tick();
        CHECK(f.toasts().size() == 1);
        now += 1;
        f.tick();
        CHECK(f.toasts().isEmpty());
        CHECK(f.entries().size() == 1 && !at(f.entries(), 0).value("active").toBool());
    }

    // --- duplicates coalesce with a count; a repeat restarts the time ---
    {
        NotificationFeed f;
        make(f);
        f.post(QStringLiteral("No such key"));
        now += 3000;
        f.post(QStringLiteral("No such key"));
        f.post(QStringLiteral("No such key"));
        CHECK(f.toasts().size() == 1 && at(f.toasts(), 0).value("count").toInt() == 3);
        now += 3000;  // 6 s after the first, 3 s after the last
        f.tick();
        CHECK(f.toasts().size() == 1);
        // The same text at another severity is another entry.
        f.post(QStringLiteral("No such key"), NotificationFeed::Error);
        CHECK(f.toasts().size() == 2);
    }

    // --- warnings and errors stay until dismissed, whatever the time ---
    {
        NotificationFeed f;
        make(f);
        f.post(QStringLiteral("disk nearly full"), NotificationFeed::Warning);
        f.post(QStringLiteral("take failed"), NotificationFeed::Error);
        now += 3600 * 1000;
        f.tick();
        CHECK(f.toasts().size() == 2 && f.heldCount() == 2);
        CHECK(f.worst() == NotificationFeed::Error);
        // Newest first.
        CHECK(at(f.toasts(), 0).value("text").toString() == QStringLiteral("take failed"));
        f.dismiss(at(f.toasts(), 0).value("id").toInt());
        CHECK(f.heldCount() == 1 && f.worst() == NotificationFeed::Warning);
        f.dismissAll();
        CHECK(f.heldCount() == 0 && f.toasts().isEmpty() && f.worst() == -1);
        CHECK(f.entries().size() == 2);  // both in the recent list
        f.clearRecent();
        CHECK(f.entries().isEmpty());
    }

    // --- at most toastLimit toasts; the popover lists everything ---
    {
        NotificationFeed f;
        make(f);
        for (int i = 0; i < 5; ++i) {
            f.post(QStringLiteral("w%1").arg(i), NotificationFeed::Warning);
            ++now;
        }
        CHECK(f.toasts().size() == 3 && f.entries().size() == 5);
        CHECK(at(f.toasts(), 0).value("text").toString() == QStringLiteral("w4"));
        f.setToastLimit(1);
        CHECK(f.toasts().size() == 1);
    }

    // --- a held source: mirrored, counted, dismissed through its owner ---
    {
        NotificationFeed f;
        make(f);
        QStringList owner{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("a")};
        QObject::connect(&f, &NotificationFeed::dismissRequested,
                         [&](const QString& key, int index) {
                             if (key != QStringLiteral("notices")) return;
                             owner.removeAt(index);
                             f.setSource(key, owner, NotificationFeed::Warning);
                         });
        f.setSource(QStringLiteral("notices"), owner, NotificationFeed::Warning);
        CHECK(f.toasts().size() == 2 && f.heldCount() == 2);
        int a_id = -1;
        for (const QVariant& v : f.toasts())
            if (v.toMap().value("text") == QStringLiteral("a")) {
                CHECK(v.toMap().value("count").toInt() == 2);
                a_id = v.toMap().value("id").toInt();
            }
        now += 3600 * 1000;
        f.tick();
        CHECK(f.heldCount() == 2);
        // Both occurrences go, through the owner.
        f.dismiss(a_id);
        CHECK(owner == QStringList{QStringLiteral("b")});
        CHECK(f.heldCount() == 1);
        // The owner dropping one on its own moves it to the recent list.
        owner.clear();
        f.setSource(QStringLiteral("notices"), owner, NotificationFeed::Warning);
        CHECK(f.heldCount() == 0 && f.entries().size() == 2);
        // Its own toast: listed and counted, not in the toast stack.
        f.setSource(QStringLiteral("render"), {QStringLiteral("Render failed")},
                    NotificationFeed::Warning, true);
        CHECK(f.heldCount() == 1 && f.toasts().isEmpty());
    }

    // --- a held source whose owner refuses keeps its entry ---
    {
        NotificationFeed f;
        make(f);
        f.setSource(QStringLiteral("render"), {QStringLiteral("Rendering 50%")},
                    NotificationFeed::Info, true);
        f.dismiss(at(f.entries(), 0).value("id").toInt());
        CHECK(f.entries().size() == 1 && at(f.entries(), 0).value("active").toBool());
        now += 3600 * 1000;
        f.tick();  // owned info does not expire
        CHECK(at(f.entries(), 0).value("active").toBool());
    }

    // --- a session opened: unowned entries and history go, held stay ---
    {
        NotificationFeed f;
        make(f);
        f.post(QStringLiteral("x"), NotificationFeed::Error);
        f.setSource(QStringLiteral("notices"), {QStringLiteral("held")},
                    NotificationFeed::Warning);
        f.reset();
        CHECK(f.entries().size() == 1 && f.heldCount() == 1);
    }
    return 0;
}
