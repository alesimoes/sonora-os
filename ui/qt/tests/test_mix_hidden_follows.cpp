// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the operator hid stays hidden in the Mix window, in the real QML on
// the offscreen platform: tracks hidden before the session arrived (a restart,
// or another session opened and this one again), tracks moved or armed after
// they were hidden, a hidden bus across Edit and Mix, the closed Groups list and the
// collapsed strip sections. No wall-clock waits.
#include <QGuiApplication>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "clarity_rig.h"
#include "engine_saver.h"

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

constexpr int kTracks = 4;
using Set = std::vector<int>;

void show(ClarityRig& r, const char* window) {
    r.session.setWindow(k(window));
    r.settle();
    r.polish();
}

// The tracks whose Mix strip is drawn.
Set mix_set(ClarityRig& r) {
    show(r, "mix");
    Set out;
    for (int t = 0; t < r.session.trackCount(); ++t) {
        QQuickItem* z = named(r.root, k("faderZone") + QString::number(t));
        if (z != nullptr && z->parentItem()->isVisible()) out.push_back(t);
    }
    return out;
}

bool save(ClarityRig& r, std::string& why) {
    if (!r.session.saveSession(why)) return false;
    r.settle();
    return !r.session.saveWaiting();
}

bool open_file(ClarityRig& r, const QString& file) {
    std::string why;
    if (!r.session.openSessionFile(file, true, why)) {
        std::fprintf(stderr, "open %s: %s\n", qPrintable(file), why.c_str());
        return false;
    }
    r.settle();
    r.polish();
    return true;
}

// Another session of as many tracks, saved as the interface saves one.
QString other_session(const QString& dir) {
    model::Snapshot base = make_empty_session(kTracks, 48000);
    base.settings.name = "Other";
    ModelDocument doc(base);
    doc.set_saver(ui::testing::engine_saver());
    SyntheticPeakSource peaks(48000, 120.0);
    SessionModel s(doc, peaks, true);
    s.setSessionsDir(dir);
    std::string why;
    if (!s.saveSession(why)) {
        std::fprintf(stderr, "saving: %s\n", why.c_str());
        return {};
    }
    return s.sessionFile();
}

int reopened_session() {
    ClarityRig r(kTracks);
    CHECK(r.open("edit"));
    std::string why;
    CHECK(save(r, why));
    const QString mine = r.session.sessionFile();
    const QString other = other_session(r.dir.path());
    CHECK(!mine.isEmpty() && !other.isEmpty() && mine != other);
    CHECK(r.views.model.setHiddenHeld(1, true) && r.views.model.setHiddenHeld(3, true));
    r.settle();
    CHECK((mix_set(r) == Set{0, 2}));

    // Another session starts with all its strips, none hidden by the last one's.
    CHECK(open_file(r, other));
    CHECK((mix_set(r) == Set{0, 1, 2, 3}));
    CHECK(open_file(r, mine));
    CHECK((mix_set(r) == Set{0, 2}));
    std::printf("  hidden tracks follow the session: ok\n");
    return 0;
}

// A restart: the window loads before the session it will show.
int after_a_restart() {
    ClarityRig r(kTracks);
    CHECK(r.open("edit"));
    std::string why;
    CHECK(save(r, why));
    const QString mine = r.session.sessionFile();
    CHECK(r.views.model.setHiddenHeld(1, true) && r.views.model.setHiddenHeld(3, true));

    ClarityRig again(kTracks);
    again.views.store = r.views.store;
    CHECK(again.open("mix"));
    CHECK(open_file(again, mine));
    CHECK((mix_set(again) == Set{0, 2}));
    std::printf("  hidden tracks after a restart: ok\n");
    return 0;
}

int moved_track() {
    ClarityRig r(kTracks);
    CHECK(r.open("edit"));
    CHECK(r.views.model.setHiddenHeld(1, true));
    r.settle();
    CHECK((mix_set(r) == Set{0, 2, 3}));
    CHECK(r.session.dropTracks(1, 0));
    r.settle();
    CHECK((mix_set(r) == Set{1, 2, 3}));
    std::printf("  a moved hidden track stays the hidden one: ok\n");
    return 0;
}

// An armed track is never hidden (it would record unseen): both windows draw
// it, and drop it again once it is disarmed.
int armed_hidden_track() {
    ClarityRig r(kTracks);
    CHECK(r.open("edit"));
    CHECK(r.views.model.setHiddenHeld(1, true));
    r.settle();
    const auto header_shown = [&r]() {
        show(r, "edit");
        QQuickItem* h = named(r.root, k("trackHeader1"));
        return h != nullptr && h->isVisible();
    };
    CHECK(!header_shown());
    CHECK((mix_set(r) == Set{0, 2, 3}));

    r.shell.armClick(1, Qt::NoModifier, {});
    r.settle();
    CHECK(r.shell.armed().value(1));
    CHECK((mix_set(r) == Set{0, 1, 2, 3}));
    CHECK(header_shown());

    r.shell.armClick(1, Qt::NoModifier, {});
    r.settle();
    CHECK(!r.shell.armed().value(1));
    CHECK((mix_set(r) == Set{0, 2, 3}));
    CHECK(!header_shown());
    std::printf("  an armed hidden track shows in both windows: ok\n");
    return 0;
}

int window_switches() {
    ClarityRig r(kTracks);
    // Wide enough for the Groups list to start open, as on the owner's screen.
    r.view.setResizeMode(QQuickView::SizeRootObjectToView);
    CHECK(r.open("mix", 1920, 900));
    r.sends.newBus();
    r.settle();
    r.polish();
    CHECK(r.sends.auxes().size() == 1);
    QQuickItem* mix = named(r.root, k("mixWindow"));
    CHECK(QMetaObject::invokeMethod(mix, "setStripHidden", Q_ARG(QVariant, k("a0")),
                                    Q_ARG(QVariant, true)));
    r.mixer.setShowSends(false);
    r.mixer.setShowInsertsAE(false);
    show(r, "edit");
    QQuickItem* editList = named(r.root, k("groupsList"));
    QQuickItem* mixList = named(r.root, k("mixGroupsList"));
    CHECK(editList != nullptr && mixList != nullptr && editList->property("open").toBool());
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(named(editList, k("groupsListToggle"))));
    r.polish();
    CHECK(!editList->property("open").toBool());
    for (const char* window : {"mix", "edit", "mix"}) {
        show(r, window);
        CHECK(!mixList->property("open").toBool() && !editList->property("open").toBool());
    }
    CHECK(named(r.root, k("aux0")) != nullptr && !named(r.root, k("aux0"))->isVisible());
    CHECK(!r.mixer.showSends() && !r.mixer.showInsertsAE());
    std::printf("  bus, Groups list and sections across Edit and Mix: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    int failed = 0;
    failed += reopened_session();
    failed += after_a_restart();
    failed += moved_track();
    failed += armed_hidden_track();
    failed += window_switches();
    if (failed != 0) return 1;
    std::printf("ui mix hidden follows: all checks passed\n");
    return 0;
}
