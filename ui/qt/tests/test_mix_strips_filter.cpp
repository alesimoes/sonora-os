// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Strips menu's name filter and its "only buses" / "only tracks" choices,
// and the hidden buses and VCAs of a session opened again, in the real QML on
// the offscreen platform. No wall-clock waits.
#include <QGuiApplication>
#include <cstdio>
#include <string>

#include "clarity_rig.h"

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

constexpr int kTracks = 3;

// Three tracks, two aux buses and a VCA, on the Mix window with the menu open.
struct Menu {
    ClarityRig r{kTracks};
    QQuickItem* mix = nullptr;
    QQuickItem* popup = nullptr;

    bool build() {
        if (!r.open("mix", 1920, 900)) return false;
        r.sends.newBus();
        r.sends.newBus();
        if (!r.mixer.newVca(k("Rhythm"))) return false;
        return attach(r);
    }
    bool attach(ClarityRig& rig) {
        rig.settle();
        rig.polish();
        mix = named(rig.root, k("mixWindow"));
        popup = named(rig.root, k("stripsPopup"));
        if (mix == nullptr || popup == nullptr) return false;
        QMetaObject::invokeMethod(popup, "toggle");
        rig.polish();
        return popup->isVisible();
    }
    bool click(const char* name) {
        QQuickItem* i = named(r.root, k(name));
        if (i == nullptr) return false;
        const bool ok = QMetaObject::invokeMethod(i, "clicked", Q_ARG(QVariant, QVariant()));
        r.settle();
        r.polish();
        return ok;
    }
    bool row(const char* key) { return named(r.root, k("stripsRow_") + k(key)) != nullptr; }
    int hidden() const { return mix->property("hiddenCount").toInt(); }
    bool is_hidden(const char* key) const {
        QVariant out;
        QMetaObject::invokeMethod(mix, "isHidden", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, k(key)));
        return out.toBool();
    }
};

int filter_rows() {
    Menu m;
    CHECK(m.build());
    m.r.shell.routeKeysFrom(&m.r.view);
    QQuickItem* field = named(m.r.root, k("stripsFilter"));
    CHECK(field != nullptr);
    CHECK(m.row("t0") && m.row("a0") && m.row("a1") && m.row("v0"));
    CHECK(!named(m.r.root, k("stripsHideMatching"))->isVisible());

    // The keys typed land in the field and run no command.
    QTest::mouseClick(&m.r.view, Qt::LeftButton, Qt::NoModifier, centre(field));
    CHECK(field->hasActiveFocus());
    const QString status = m.r.shell.property("statusText").toString();
    for (const char c : std::string("rhY")) QTest::keyClick(&m.r.view, c);
    QTest::keyClick(&m.r.view, Qt::Key_Space);
    CHECK(field->property("text").toString().compare(k("rhy "), Qt::CaseInsensitive) == 0);
    CHECK(m.r.shell.property("statusText").toString() == status);
    QTest::keyClick(&m.r.view, Qt::Key_Backspace);
    m.r.polish();

    // Case-insensitive: only the VCA is listed, and only it is hidden.
    CHECK(m.row("v0") && !m.row("t0") && !m.row("a0"));
    CHECK(m.click("stripsHideMatching"));
    CHECK(m.hidden() == 1 && m.is_hidden("v0") && !m.is_hidden("a0"));
    CHECK(m.click("stripsShowMatching"));
    CHECK(m.hidden() == 0);

    // A kind button acts on every strip of its kind, filtered out or not.
    CHECK(m.click("stripsKind_a"));
    CHECK(m.hidden() == 2 && m.is_hidden("a0") && m.is_hidden("a1"));
    CHECK(m.click("stripsKind_a"));

    // Closing forgets the filter and gives the keyboard back.
    CHECK(QMetaObject::invokeMethod(m.popup, "toggle"));
    m.r.polish();
    CHECK(!field->hasActiveFocus() && field->property("text").toString().isEmpty());
    std::printf("  filter by name, hide and show matching: ok\n");
    return 0;
}

int only_one_kind() {
    Menu m;
    CHECK(m.build());
    CHECK(m.click("stripsOnlyBuses"));
    for (const char* key : {"t0", "t1", "t2", "v0"}) CHECK(m.is_hidden(key));
    CHECK(!m.is_hidden("a0") && !m.is_hidden("a1"));
    CHECK(m.click("stripsOnlyTracks"));
    for (const char* key : {"a0", "a1", "v0"}) CHECK(m.is_hidden(key));
    CHECK(!m.is_hidden("t0") && !m.is_hidden("t1") && !m.is_hidden("t2"));
    CHECK(m.click("stripsShowAll"));
    CHECK(m.hidden() == 0);
    std::printf("  show only buses, show only tracks: ok\n");
    return 0;
}

int reopened() {
    Menu m;
    CHECK(m.build());
    CHECK(m.click("stripsRow_a1") && m.click("stripsRow_v0"));
    std::string why;
    CHECK(m.r.session.saveSession(why));
    m.r.settle();
    CHECK(!m.r.session.saveWaiting());
    const QString mine = m.r.session.sessionFile();

    CHECK(m.r.session.openSessionFile(mine, true, why));
    m.r.settle();
    m.r.polish();
    CHECK(m.hidden() == 2 && m.is_hidden("a1") && m.is_hidden("v0") && !m.is_hidden("a0"));

    // A bus added leaves the hidden one hidden.
    m.r.sends.newBus();
    m.r.settle();
    m.r.polish();
    CHECK(m.hidden() == 2 && m.is_hidden("a1") && !m.is_hidden("a2"));
    std::printf("  hidden buses and VCAs across reopening: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (filter_rows() != 0 || only_one_kind() != 0 || reopened() != 0) return 1;
    std::printf("ui mix strips filter: all checks passed\n");
    return 0;
}
