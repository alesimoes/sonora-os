// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loudness monitor's source selector (ADR-0354 section 1):
//   - the Master, then the buses, then the tracks;
//   - a choice made while the monitor is closed is only remembered, and the
//     open window sends it; the closing window sends Off;
//   - a choice that cannot be sent (the engine gone, the command refused) is
//     refused with a held reason and the selection does not move;
//   - a strip that disappears while monitored sends the monitor back to the
//     Master and says so;
//   - a restarted engine is asked again; a new session starts clean.
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <cstdio>
#include <utility>
#include <vector>

#include "loudness/monitor_source_model.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

using namespace sonora::ui;

namespace {

struct Spy {
    std::vector<std::pair<MonitorKind, uint64_t>> sent;
    bool ok = true;
    uint64_t seq = 0;
    MonitorSourceModel model{[this](MonitorKind k, uint64_t id) -> uint64_t {
        if (!ok) return 0;
        sent.emplace_back(k, id);
        return ++seq;
    }};
};

std::vector<StripEntry> strips() {
    return {{MonitorKind::Bus, 0, QStringLiteral("Bus 1")},
            {MonitorKind::Track, 0, QStringLiteral("Kick")},
            {MonitorKind::Track, 1, QStringLiteral("Snare")}};
}

}  // namespace

int main() {
    Spy s;
    MonitorSourceModel& m = s.model;
    m.setAlive(true);

    // Just the Master before the session has strips.
    CHECK(m.entries().size() == 1);
    CHECK(m.currentIndex() == 0);
    CHECK(m.currentLabel() == QStringLiteral("Master"));
    CHECK(!m.active());

    m.syncStrips(strips());
    const QVariantList e = m.entries();
    CHECK(e.size() == 4);
    CHECK(e[0].toMap()[QStringLiteral("label")].toString() == QStringLiteral("Master"));
    CHECK(e[1].toMap()[QStringLiteral("label")].toString() == QStringLiteral("Bus 1"));
    CHECK(e[2].toMap()[QStringLiteral("label")].toString() == QStringLiteral("Kick"));
    CHECK(e[3].toMap()[QStringLiteral("kind")].toInt() == static_cast<int>(MonitorKind::Track));
    CHECK(e[0].toMap()[QStringLiteral("current")].toBool());

    // Closed: a choice is remembered, nothing is sent.
    CHECK(m.select(2));
    CHECK(m.currentIndex() == 2 && m.currentLabel() == QStringLiteral("Kick"));
    CHECK(s.sent.empty());

    // Opening sends the wanted source.
    CHECK(m.activate());
    CHECK(m.active());
    CHECK(s.sent.size() == 1 && s.sent[0].first == MonitorKind::Track && s.sent[0].second == 0);
    CHECK(m.activate());   // already active: no second command
    CHECK(s.sent.size() == 1);

    // Open: a choice is sent.
    CHECK(m.select(3));
    CHECK(s.sent.size() == 2 && s.sent[1].first == MonitorKind::Track && s.sent[1].second == 1);
    CHECK(m.currentIndex() == 3);

    // A refused command: the selection stays on the strip the engine listens to.
    s.ok = false;
    CHECK(!m.select(1));
    CHECK(m.currentIndex() == 3);
    CHECK(!m.refusal().isEmpty());
    s.ok = true;
    CHECK(m.select(1));
    CHECK(m.refusal().isEmpty());

    // The engine gone: refused, with the reason held.
    m.setAlive(false);
    CHECK(!m.select(0));
    CHECK(m.currentIndex() == 1);
    CHECK(m.refusal().contains(QStringLiteral("engine")));
    m.setAlive(true);
    m.clearRefusal();
    CHECK(m.refusal().isEmpty());

    // By kind and id, as the strip's context menu does.
    CHECK(!m.selectStrip(static_cast<int>(MonitorKind::Track), 7));
    CHECK(!m.refusal().isEmpty());
    CHECK(!m.selectStrip(static_cast<int>(MonitorKind::Off), 0));
    CHECK(m.selectStrip(static_cast<int>(MonitorKind::Track), 1));
    CHECK(m.currentLabel() == QStringLiteral("Snare"));
    CHECK(m.refusal().isEmpty());

    // The monitored strip is removed: back to the Master, told, and said.
    std::vector<StripEntry> fewer = strips();
    fewer.pop_back();
    const std::size_t before = s.sent.size();
    m.syncStrips(fewer);
    CHECK(m.currentIndex() == 0 && m.wantedKind() == MonitorKind::Master);
    CHECK(s.sent.size() == before + 1 && s.sent.back().first == MonitorKind::Master);
    CHECK(m.refusal().contains(QStringLiteral("removed")));
    CHECK(m.entries().size() == 3);

    // A strip renamed or added with the same selection keeps it.
    CHECK(m.select(2));
    std::vector<StripEntry> more = fewer;
    more.push_back({MonitorKind::Track, 2, QStringLiteral("Hat")});
    m.syncStrips(more);
    CHECK(m.currentLabel() == QStringLiteral("Kick"));

    // Closing sends Off.
    m.deactivate();
    CHECK(!m.active());
    CHECK(s.sent.back().first == MonitorKind::Off);
    CHECK(m.currentLabel() == QStringLiteral("Kick"));   // remembered for next time

    // A restarted engine has its tap Off again: opening asks anew.
    CHECK(m.activate());
    const std::size_t asked = s.sent.size();
    m.engineLost();
    CHECK(!m.active());
    CHECK(m.activate());
    CHECK(s.sent.size() == asked + 1);

    // Opening with the engine gone is refused and held, not pretended.
    m.deactivate();
    m.setAlive(false);
    CHECK(!m.activate());
    CHECK(!m.active() && !m.refusal().isEmpty());

    // A new session: no strips, the Master, no held notice.
    m.setAlive(true);
    m.sessionOpened();
    CHECK(m.entries().size() == 1 && m.currentIndex() == 0);
    CHECK(m.refusal().isEmpty() && !m.active());
    return 0;
}
