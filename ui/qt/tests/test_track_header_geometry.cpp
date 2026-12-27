// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit track header at every height, in the real QML on the offscreen
// platform: with two groups, takes, I/O chips, the filters and the header
// bands, no two visible items of a header touch or overlap, and none reaches
// the bottom separator. Geometry only; no wall clock.
// SONORA_SHOT_DIR, when set, also gets a picture of the header at each height.
#include <QGuiApplication>
#include <QImage>
#include <QQmlContext>
#include <algorithm>
#include <cstdio>
#include <vector>

#include "clarity_rig.h"
#include "io_setup_model.h"
#include "track_filter_model.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::test;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

const char* const kItems[] = {
    "kindBadge", "trackName", "takes", "autolanes", "playlistSelector", "headerGroupTags",
    "editTrackInput", "editTrackOutput", "arm", "editInput", "editSolo", "editMute",
    "editAutoMode", "headerGain", "trackHeightButton", "editMeter", "headerFader", "headerPan",
    "headerFilters", "headerConsole", "headerInserts", "headerSends"};
// Flat decorations on the leading edge: beside everything, but never on the separator.
const char* const kEdge[] = {"trackColour", "headerGroupBar"};

struct Placed {
    const char* name;
    QRectF r;
};

std::vector<Placed> placed(ClarityRig& rig, QQuickItem* header, const char* const* names, int n) {
    std::vector<Placed> out;
    for (int i = 0; i < n; ++i) {
        QQuickItem* it = named(rig.root, k(names[i]) + QStringLiteral("0"));
        if (it == nullptr || !it->isVisible() || it->width() <= 0 || it->height() <= 0) continue;
        out.push_back({names[i], it->mapRectToItem(header, QRectF(0, 0, it->width(), it->height()))});
    }
    return out;
}

void dump(const std::vector<Placed>& all) {
    for (const Placed& p : all)
        std::fprintf(stderr, "    %-18s x %6.1f..%6.1f  y %6.1f..%6.1f\n", p.name, p.r.left(),
                     p.r.right(), p.r.top(), p.r.bottom());
}

// At least one pixel between the two, sideways or up and down.
bool apart(const QRectF& a, const QRectF& b) {
    constexpr double gap = 0.99;
    return b.left() - a.right() >= gap || a.left() - b.right() >= gap ||
           b.top() - a.bottom() >= gap || a.top() - b.bottom() >= gap;
}

int faults(ClarityRig& rig, const char* label) {
    QQuickItem* header = named(rig.root, k("trackHeader0"));
    const auto items = placed(rig, header, kItems, static_cast<int>(std::size(kItems)));
    const auto edge = placed(rig, header, kEdge, static_cast<int>(std::size(kEdge)));
    const double bottom = header->height() - 1.0, right = header->width() - 1.0;
    int bad = 0;
    const auto say = [&](const char* a, const char* what) {
        std::fprintf(stderr, "  %s, height %.1f: %s %s\n", label, header->height(), a, what);
        ++bad;
    };
    for (const Placed& p : edge)
        if (p.r.bottom() > bottom + 0.01) say(p.name, "covers the separator");
    for (std::size_t i = 0; i < items.size(); ++i) {
        const Placed& p = items[i];
        if (p.r.bottom() > bottom + 0.01) say(p.name, "covers the separator");
        if (p.r.top() < -0.01 || p.r.left() < -0.01 || p.r.right() > right + 0.01)
            say(p.name, "is outside the header");
        for (std::size_t j = i + 1; j < items.size(); ++j)
            if (!apart(p.r, items[j].r)) say(p.name, items[j].name);
    }
    if (bad > 0) dump(items);
    return bad;
}

// Not overlapping is nothing if the control is gone: what a header of this
// height owes the operator. Below 46 px only the name and R I S M; the I/O
// chips and the height button also go when a large header has I/O switched off.
int missing(ClarityRig& rig, const char* label, bool io_on) {
    QQuickItem* header = named(rig.root, k("trackHeader0"));
    const double h = header->height();
    std::vector<const char*> must = {"trackName", "arm", "editInput", "editSolo", "editMute",
                                     "editMeter"};
    const auto owe = [&must](std::initializer_list<const char*> more) {
        must.insert(must.end(), more.begin(), more.end());
    };
    const bool io_row = h < 96 || io_on;
    if (h >= 46) owe({"takes", "autolanes", "playlistSelector", "editAutoMode", "headerGain"});
    if (h >= 46 && io_row) owe({"editTrackInput", "editTrackOutput"});
    if (h >= 60) owe({"kindBadge", "headerGroupTags"});
    if (h >= 60 && io_row) owe({"trackHeightButton"});
    // Phase, HP and LP from Medium up; a tall one has the whole console row.
    if (h >= 60) owe({h >= 170 ? "headerFilters" : "headerConsole"});
    const auto items = placed(rig, header, kItems, static_cast<int>(std::size(kItems)));
    int bad = 0;
    for (const char* name : must) {
        bool there = false;
        for (const Placed& p : items) there = there || std::string(p.name) == name;
        if (there) continue;
        std::fprintf(stderr, "  %s, height %.1f: %s is not shown\n", label, h, name);
        ++bad;
    }
    return bad;
}

void picture(ClarityRig& rig, const QString& name) {
    const QByteArray dir = qgetenv("SONORA_SHOT_DIR");
    if (dir.isEmpty()) return;
    QQuickItem* h = named(rig.root, k("trackHeader0"));
    const QImage shot = rig.view.grabWindow();
    const QRect area = rect_in(rig.root, h).toAlignedRect();
    const double dpr = shot.devicePixelRatio();
    shot.copy(QRect(area.topLeft() * dpr, area.size() * dpr))
        .save(QString::fromLocal8Bit(dir) + QStringLiteral("/") + name + QStringLiteral(".png"));
}

int geometry() {
    ClarityRig rig(4);
    TrackFilterModel filters(rig.session);
    IoSetupModel io(rig.doc, rig.session);
    io.setEngine([]() { return 8; }, []() { return 2; }, []() { return false; },
                 [](int) { return false; });
    io.setNamesFile(io_names_path(rig.dir.path().toStdString()));
    rig.view.rootContext()->setContextProperty(QStringLiteral("trackFilters"), &filters);
    CHECK(rig.open("edit", 1920, 900));
    rig.root->setProperty("io", QVariant::fromValue(&io));
    CHECK(rig.session.controller().select_tracks({0, 1}));
    for (const char* group : {"Bateria", "Bateria 2"})
        CHECK(rig.session.createGroup(k(group), k("mix"), {k("volume"), k("mute")}, -1));
    std::string why;
    CHECK(rig.session.controller().duplicate_playlist(0, why));
    rig.session.documentUpdated();
    rig.settle();
    rig.polish();

    // The fixture is the owner's track: everything that competes for room is there.
    CHECK(rig.views.model.setHeight(0, "medium", why));
    rig.polish();
    for (const char* must : {"headerGroupTags0", "takes0", "autolanes0", "playlistSelector0",
                             "editTrackInput0", "editTrackOutput0", "trackHeightButton0"}) {
        QQuickItem* it = named(rig.root, k(must));
        if (it == nullptr || !it->isVisible() || it->width() <= 0) {
            std::fprintf(stderr, "the fixture does not show %s\n", must);
            return 1;
        }
    }

    int bad = 0;
    struct Bands {
        const char* label;
        std::vector<const char*> toggles;
    };
    // From the default (I/O alone): every band, then none.
    const Bands bands[] = {{"io", {}}, {"all bands", {"inserts", "sends", "fader"}},
                           {"no band", {"io", "inserts", "sends", "fader"}}};
    for (const Bands& b : bands) {
        for (const char* t : b.toggles) CHECK(rig.views.model.toggleHeaderView(k(t)));
        const auto at = [&](const QString& size) {
            rig.polish();
            const std::string label = std::string(b.label) + " " + size.toStdString();
            bad += faults(rig, label.c_str());
            bad += missing(rig, label.c_str(), std::string(b.label) != "no band");
            // A band that fits at a named height is drawn, not just dropped.
            if (std::string(b.label) == "all bands" && (size == k("large") || size == k("jumbo"))) {
                for (const char* band : {"headerFader0", "headerInserts0", "headerSends0"}) {
                    QQuickItem* it = named(rig.root, k(band));
                    if (it == nullptr || !it->isVisible()) {
                        std::fprintf(stderr, "  %s: %s is not drawn\n", label.c_str(), band);
                        ++bad;
                    }
                }
            }
            picture(rig, QString::fromStdString(label).replace(QLatin1Char(' '), QLatin1Char('_')));
        };
        for (const char* preset : {"mini", "small", "medium", "large", "jumbo", "extreme"}) {
            CHECK(rig.views.model.setHeight(0, preset, why));
            at(k(preset));
        }
        for (const int px : {46, 52, 59, 60, 64, 65, 66, 72, 95, 96, 120, 170}) {
            CHECK(rig.views.model.setHeightPx(0, px, why));
            at(QString::number(px));
        }
    }
    if (bad > 0) std::fprintf(stderr, "%d faults\n", bad);
    CHECK(bad == 0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (geometry()) return 1;
    std::printf("track header geometry: ok\n");
    return 0;
}
