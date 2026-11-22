// SPDX-License-Identifier: GPL-3.0-or-later
//
// The quiet "saved HH:MM" (ADR-0303, plan ui.autosave_restore): shown only for
// an autosave written after the session was shown, forgotten with the session,
// and silent on every other channel. File and time are fakes; nothing waits.
#include <QCoreApplication>
#include <QSignalSpy>
#include <cstdint>
#include <cstdio>

#include "autosave_stamp.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

using sonora::ui::AutosaveStamp;

namespace {

struct Disk {
    QString file = QStringLiteral("/s/A/A.sonora");
    uint64_t written = 0;
};

int an_autosave_of_an_earlier_run_is_not_claimed() {
    Disk d;
    d.written = 1'700'000'000'000ULL;
    AutosaveStamp s([&d] { return d.file; }, [&d](const QString&) { return d.written; }, 0);
    s.refresh();
    CHECK(s.text().isEmpty());
    s.refresh();
    CHECK(s.text().isEmpty());
    return 0;
}

int a_newer_autosave_reads_saved_hh_mm_once() {
    Disk d;
    d.written = 1'700'000'000'000ULL;
    AutosaveStamp s([&d] { return d.file; }, [&d](const QString&) { return d.written; }, 0);
    s.refresh();
    QSignalSpy changed(&s, &AutosaveStamp::textChanged);
    d.written += 60'000;
    s.refresh();
    s.refresh();
    CHECK(s.text() == AutosaveStamp::format(d.written));
    CHECK(s.text().startsWith(QStringLiteral("saved ")) && s.text().size() == 11);
    CHECK(changed.count() == 1);
    d.written += 60'000;
    s.refresh();
    CHECK(changed.count() == 2);
    return 0;
}

int another_session_or_untitled_starts_clean() {
    Disk d;
    AutosaveStamp s([&d] { return d.file; }, [&d](const QString&) { return d.written; }, 0);
    s.refresh();
    d.written = 1'700'000'060'000ULL;
    s.refresh();
    CHECK(!s.text().isEmpty());
    d.file = QStringLiteral("/s/B/B.sonora");
    s.refresh();
    CHECK(s.text().isEmpty());
    d.file.clear();
    d.written = 1'700'000'120'000ULL;
    s.refresh();
    CHECK(s.text().isEmpty());
    return 0;
}

int format_of_zero_is_empty() {
    CHECK(AutosaveStamp::format(0).isEmpty());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    int rc = 0;
    rc |= an_autosave_of_an_earlier_run_is_not_claimed();
    rc |= a_newer_autosave_reads_saved_hh_mm_once();
    rc |= another_session_or_untitled_starts_clean();
    rc |= format_of_zero_is_empty();
    if (rc == 0) std::printf("ok\n");
    return rc;
}
