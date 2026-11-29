// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track height presets through TrackViewModel (ADR-0106): the six names and
// an unknown one refused in words; "up" and "down" and their ends; several
// rows at once, every row, and the selected rows; "fit" sharing the track
// area; the drag of a row's lower edge clamped between mini and extreme; and
// the track.height command acting on its target or, without one, on the
// selection. No window: the model over a fake store and a fake session.
#include <QCoreApplication>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "sonora/command.h"
#include "track_view_model.h"
#include "track_views.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                             \
        }                                                                         \
    } while (0)

namespace {

struct World {
    std::string session = "one";
    int count = 4;
    std::vector<int> selected;
    double base = 64.0, area = 640.0;
    int revealed = -1;
    FakeTrackViewStore store;
    TrackViewSource source() {
        return {[this] { return session; },
                [this] { return count; },
                [](int i) { return std::uint64_t(100 + i); },
                [](int i) { return "Track " + std::to_string(i); },
                [](int) { return false; },
                [this] { return selected; },
                [this] { return base; },
                [this] { return area; },
                [this](int row) { revealed = row; }};
    }
    double scale(const TrackViewModel& m, int i) { return m.row(i, std::uint64_t(100 + i)).scale; }
};

bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

}  // namespace

static int names() {
    World w;
    TrackViewModel m(w.store, w.source());
    std::string why;
    for (TrackHeight h : kTrackHeights) {
        CHECK(m.setHeight(0, track_height_name(h), why));
        CHECK(near(w.scale(m, 0), height_scale(h)));
        CHECK(m.heightOf(0) == QString::fromLatin1(track_height_name(h)));
    }
    // An unknown name is refused, says which names there are, and changes nothing.
    CHECK(!m.setHeight(0, "huge", why));
    CHECK(why.find("mini") != std::string::npos && why.find("extreme") != std::string::npos);
    CHECK(near(w.scale(m, 0), height_scale(TrackHeight::Extreme)));
    CHECK(!m.setHeight(9, "mini", why));
    return 0;
}

static int up_and_down() {
    World w;
    TrackViewModel m(w.store, w.source());
    std::string why;
    CHECK(m.setHeight(1, "up", why) && m.heightOf(1) == QStringLiteral("large"));
    CHECK(m.setHeight(1, "down", why) && m.setHeight(1, "down", why) && m.heightOf(1) == QStringLiteral("small"));
    CHECK(m.setHeight(1, "down", why) && m.heightOf(1) == QStringLiteral("mini"));
    // At the end of the scale: refused, in words, naming the track.
    CHECK(!m.setHeight(1, "down", why) && why.find("Track 1") != std::string::npos);
    CHECK(m.setHeight(1, "extreme", why) && !m.setHeight(1, "up", why));
    return 0;
}

static int several() {
    World w;
    TrackViewModel m(w.store, w.source());
    std::string why;
    CHECK(m.setHeights({0, 2}, "jumbo", why));
    CHECK(m.heightOf(0) == QStringLiteral("jumbo") && m.heightOf(1) == QStringLiteral("medium") &&
          m.heightOf(2) == QStringLiteral("jumbo"));
    // Every track (Ctrl-click on a height).
    CHECK(m.setAllHeightsHeld(QStringLiteral("small")));
    for (int i = 0; i < w.count; ++i) CHECK(m.heightOf(i) == QStringLiteral("small"));
    // The selected ones, and the row the menu was opened on with them.
    w.selected = {1, 2};
    CHECK(m.setSelectedHeightsHeld(3, QStringLiteral("large")));
    CHECK(m.heightOf(0) == QStringLiteral("small") && m.heightOf(1) == QStringLiteral("large") &&
          m.heightOf(2) == QStringLiteral("large") && m.heightOf(3) == QStringLiteral("large"));
    // One row at the end does not refuse the step of the others.
    CHECK(m.setHeight(1, "extreme", why));
    CHECK(m.setHeights({1, 2}, "up", why) && m.heightOf(2) == QStringLiteral("jumbo"));
    // All of them at the end is a refusal, held for the operator.
    CHECK(m.setAllHeightsHeld(QStringLiteral("extreme")));
    QString held;
    QObject::connect(&m, &TrackViewModel::heldNotice, [&held](const QString& t) { held = t; });
    CHECK(!m.setAllHeightsHeld(QStringLiteral("up")) && !held.isEmpty());
    return 0;
}

static int fit_and_drag() {
    World w;
    TrackViewModel m(w.store, w.source());
    std::string why;
    // Four rows share 640 px over a 64 px base row: 160 px each.
    CHECK(m.setHeights({0, 1, 2, 3}, "fit", why));
    for (int i = 0; i < 4; ++i) CHECK(near(w.scale(m, i), 2.5));
    // The list names the preset a row's own height is nearest to, and says it is its own.
    CHECK(m.heightOf(0) == QStringLiteral("jumbo"));
    CHECK(m.rows().at(0).toMap().value(QStringLiteral("custom")).toBool());
    // Nothing to fit, and no track area: refused in words.
    CHECK(!m.setHeights({}, "fit", why) && !why.empty());
    w.area = 0.0;
    CHECK(!m.setHeights({0}, "fit", why) && why.find("track area") != std::string::npos);
    w.area = 640.0;

    // The drag: any height, held between mini and extreme.
    m.dragHeight(2, 96.0);
    CHECK(near(w.scale(m, 2), 1.5));
    m.dragHeight(2, 1.0);
    CHECK(near(w.scale(m, 2), kMinRowScale));
    m.dragHeight(2, 100000.0);
    CHECK(near(w.scale(m, 2), kMaxRowScale));
    // A named height after a drag is the preset again, not the dragged height.
    CHECK(m.setHeight(2, "medium", why) && near(w.scale(m, 2), 1.0));
    CHECK(!m.rows().at(2).toMap().value(QStringLiteral("custom")).toBool());
    // A model with no view to measure refuses a height in pixels.
    World blind;
    TrackViewSource s = blind.source();
    s.base_height = nullptr;
    TrackViewModel n(blind.store, s);
    CHECK(!n.setHeightPx(0, 96.0, why) && !why.empty());
    return 0;
}

static int command() {
    World w;
    TrackViewModel m(w.store, w.source());
    CommandRegistry local;
    m.installCommands(local);
    CommandContext c;
    // No target and no selection: refused.
    c.argument = "large";
    CHECK(local.dispatch("track.height", c) != DispatchResult::Ok);
    // A target: that track.
    c.target = 2;
    CHECK(local.dispatch("track.height", c) == DispatchResult::Ok && m.heightOf(2) == QStringLiteral("large"));
    // No target: the selection, as a key sends it.
    w.selected = {0, 1};
    c.target = -1;
    c.argument = "up";
    CHECK(local.dispatch("track.height", c) == DispatchResult::Ok);
    CHECK(m.heightOf(0) == QStringLiteral("large") && m.heightOf(1) == QStringLiteral("large") &&
          m.heightOf(3) == QStringLiteral("medium"));
    c.argument = "fit";
    CHECK(local.dispatch("track.height", c) == DispatchResult::Ok && near(w.scale(m, 0), kMaxRowScale));
    c.argument = "enormous";
    CHECK(local.dispatch("track.height", c) != DispatchResult::Ok);
    // The same steps under ids of their own (ADR-0351): no argument, the selection.
    CommandContext plain;
    std::string why;
    CHECK(m.setHeights({0, 1, 2, 3}, "medium", why));
    CHECK(local.dispatch("track.height_up", plain) == DispatchResult::Ok);
    CHECK(m.heightOf(0) == QStringLiteral("large") && m.heightOf(1) == QStringLiteral("large") &&
          m.heightOf(2) == QStringLiteral("medium"));
    CHECK(local.dispatch("track.height_down", plain) == DispatchResult::Ok && m.heightOf(0) == QStringLiteral("medium"));
    CHECK(local.dispatch("track.height_fit", plain) == DispatchResult::Ok && near(w.scale(m, 1), kMaxRowScale));
    // "fit" brings the first of the fitted rows to the top of the track area.
    CHECK(w.revealed == 0);
    w.selected = {};
    CHECK(local.dispatch("track.height_up", plain) != DispatchResult::Ok);
    return 0;
}

// Per-session state resets when a session opens: another session id reads plain.
// Jumbo and taller rows disclose their automation lanes with them.
static int lanes_with_height() {
    World w;
    TrackViewModel m(w.store, w.source());
    std::string why;
    CHECK(!m.row(0, 100).lanes);
    CHECK(m.setHeight(0, "large", why) && !m.row(0, 100).lanes);
    CHECK(m.setHeight(0, "jumbo", why) && m.row(0, 100).lanes);
    CHECK(m.setHeight(0, "extreme", why) && m.row(0, 100).lanes);
    m.dragHeight(0, 64.0 * 2.0);
    CHECK(!m.row(0, 100).lanes);
    return 0;
}

static int per_session() {
    World w;
    TrackViewModel m(w.store, w.source());
    std::string why;
    CHECK(m.setHeight(0, "extreme", why) && m.active());
    w.session = "two";
    CHECK(!m.active() && near(w.scale(m, 0), 1.0));
    w.session = "one";
    CHECK(near(w.scale(m, 0), kMaxRowScale));
    return 0;
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (names() || up_and_down() || several() || fit_and_drag() || command() || lanes_with_height() || per_session()) return 1;
    std::printf("track height presets: ok\n");
    return 0;
}
