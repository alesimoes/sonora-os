// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > Listen on Phone (ADR-0361 section 4). The model over a fake
// process: off at start, READY gives the address and its QR code, LISTENERS
// and AUDIO show, an exit nobody asked for turns it off with the helper's
// words, switching off closes stdin and kills only if the helper is still
// there 2 s later. Then the real Main.qml: the Setup row appears with the
// model and the helper, the window opens from it, and its switch starts the
// helper with the engine's socket.
#include <functional>
#include <memory>
#include <vector>

#include "menu_fixture.h"
#include "phone_share_model.h"

using namespace menu_test;

namespace {

struct FakeProcess final : PhoneProcess {
    QString program;
    QStringList arguments;
    int starts = 0;
    int closed = 0;
    int kills = 0;
    QStringList written;
    bool alive = false;
    void start(const QString& p, const QStringList& a) override {
        program = p;
        arguments = a;
        ++starts;
        alive = true;
    }
    void write_line(const QString& line) override { written << line; }
    void close_input() override { ++closed; }
    void kill() override { ++kills; }
    bool running() const override { return alive; }
    void say(const char* line) { on_line(QString::fromUtf8(line)); }
    void exit(int code) {
        alive = false;
        on_exit(code);
    }
};

struct Rig {
    FakeProcess* process = nullptr;
    std::vector<std::function<void()>> later;
    std::unique_ptr<PhoneShareModel> model;
    explicit Rig(bool available = true) {
        auto p = std::make_unique<FakeProcess>();
        process = p.get();
        PhoneShareModel::Config c{QStringLiteral("/opt/sonora/bin/sonora-phone"), available,
                                  QStringLiteral("/run/sonora/engine.sock")};
        model = std::make_unique<PhoneShareModel>(c, std::move(p),
                                                  [this](int, std::function<void()> run) { later.push_back(run); });
    }
};

int off_at_start_and_on_shows_the_address() {
    Rig r;
    CHECK(!r.model->on() && !r.model->ready() && r.process->starts == 0);
    r.model->setOn(true);
    CHECK(r.model->on() && r.process->starts == 1);
    CHECK(r.process->arguments ==
          (QStringList{QStringLiteral("--control-socket"), QStringLiteral("/run/sonora/engine.sock")}));
    CHECK(!r.model->ready());
    r.process->say("READY url=http://192.168.1.20:8737/0123456789abcdef0123456789abcdef");
    CHECK(r.model->ready() && r.model->url() == QStringLiteral("http://192.168.1.20:8737/0123456789abcdef0123456789abcdef"));
    CHECK(r.model->qrSize() > 0 && r.model->qrModules().size() == r.model->qrSize() * r.model->qrSize());
    r.process->say("LISTENERS 2");
    r.process->say("AUDIO ok");
    CHECK(r.model->listeners() == 2 && r.model->audio());
    r.process->say("AUDIO none");
    CHECK(!r.model->audio());
    return 0;
}

int a_new_address_is_asked_of_the_running_helper() {
    Rig r;
    r.model->newAddress();
    r.model->setOn(true);
    r.model->newAddress();   // not ready yet: nothing to replace
    CHECK(r.process->written.isEmpty());
    r.process->say("READY url=http://192.168.1.20:8737/aa");
    r.model->newAddress();
    CHECK(r.process->written == QStringList{QStringLiteral("NEW-ADDRESS")});
    r.process->say("READY url=http://192.168.1.20:8737/bb");
    CHECK(r.model->on() && r.model->url().endsWith(QStringLiteral("/bb")) && r.process->starts == 1);
    return 0;
}

int switching_off_closes_stdin_then_kills() {
    Rig r;
    r.model->setOn(true);
    r.process->say("READY url=http://192.168.1.20:8737/aa");
    r.model->setOn(false);
    CHECK(!r.model->on() && !r.model->ready() && r.model->url().isEmpty());
    CHECK(r.process->closed == 1 && r.process->kills == 0 && r.later.size() == 1);
    r.later[0]();   // 2 s on, still running: killed
    CHECK(r.process->kills == 1);
    r.process->exit(9);
    CHECK(!r.model->on() && r.model->problem().isEmpty());   // asked for, so no complaint

    // One that leaves on its own within the 2 s is not killed.
    r.model->setOn(true);
    r.model->setOn(false);
    r.process->exit(0);
    r.later.back()();
    CHECK(r.process->kills == 1);
    return 0;
}

int a_crash_turns_it_off_with_the_reason() {
    Rig r;
    r.model->setOn(true);
    r.process->say("ERROR port 8737 is in use by another program");
    r.process->exit(1);
    CHECK(!r.model->on());
    CHECK(r.model->problem() == QStringLiteral("port 8737 is in use by another program"));
    // No automatic restart; switching on again clears the problem.
    CHECK(r.process->starts == 1);
    r.model->setOn(true);
    CHECK(r.process->starts == 2 && r.model->problem().isEmpty());
    r.process->exit(-1);
    CHECK(!r.model->on() && r.model->problem().contains(QStringLiteral("exit code -1")));
    return 0;
}

int without_the_helper_nothing_starts() {
    Rig r(false);
    r.model->setOn(true);
    CHECK(!r.model->on() && r.process->starts == 0 && !r.model->problem().isEmpty());
    return 0;
}

void click(QQuickView& view, QQuickItem* item) {
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                      item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
}

int the_window_in_main_qml() {
    Rig r;   // outlives the window that points at its model
    Window win;
    CHECK(win.open(1280, 720));
    QQuickItem* menu = named(win.root(), QStringLiteral("setupMenu"));
    CHECK(menu != nullptr);
    CHECK(show_menu(menu));
    CHECK(named(win.root(), QStringLiteral("setupPhone")) == nullptr);   // not wired: no row
    win.key(Qt::Key_Escape);
    CHECK(QTest::qWaitFor([&]() { return !menu->isVisible(); }));

    win.root()->setProperty("phoneShare", QVariant::fromValue(static_cast<QObject*>(r.model.get())));
    CHECK(show_menu(menu));
    QQuickItem* row = named(win.root(), QStringLiteral("setupPhone"));
    CHECK(row != nullptr && QTest::qWaitFor([&]() { return row->isVisible(); }));
    // Setting phoneShare changed the menu's entries, so its Repeater made
    // the rows again; the Column places them at the next polish. Until then
    // every new row sits at y 0, on top of the first one, and a click there
    // can land on Latency instead (the likely cause of this test's first CI
    // failure). The row is fourth, so
    // placed means below the top.
    CHECK(QTest::qWaitFor([&]() { return row->parentItem() != nullptr && row->parentItem()->y() > 0; }));
    click(win.view, row);
    CHECK(QTest::qWaitFor([&]() { return r.model->open(); }));
    QQuickItem* window = named(win.root(), QStringLiteral("phoneListenWindow"));
    CHECK(window != nullptr && QTest::qWaitFor([&]() { return window->isVisible(); }));
    QQuickItem* toggle = named(win.root(), QStringLiteral("phoneSwitch"));
    CHECK(toggle != nullptr);
    // The window was just shown: wait for its Column to place the switch's row.
    CHECK(QTest::qWaitFor([&]() { return toggle->parentItem() != nullptr && toggle->parentItem()->y() > 0; }));
    click(win.view, toggle);
    CHECK(r.model->on() && r.process->starts == 1);
    r.process->say("READY url=http://192.168.1.20:8737/0123456789abcdef0123456789abcdef");
    QQuickItem* url = named(win.root(), QStringLiteral("phoneUrl"));
    QQuickItem* qr = named(win.root(), QStringLiteral("phoneQr"));
    CHECK(url != nullptr && qr != nullptr);
    CHECK(QTest::qWaitFor([&]() { return url->isVisible() && qr->isVisible(); }));
    CHECK(url->property("text").toString().endsWith(QStringLiteral("0123456789abcdef")));
    CHECK(qr->property("modules").toInt() == r.model->qrSize());
    QQuickItem* heard = named(win.root(), QStringLiteral("phoneAudio"));
    CHECK(heard != nullptr);
    r.process->say("AUDIO none");
    CHECK(heard->property("text").toString().startsWith(QStringLiteral("No sound")));
    r.process->say("AUDIO ok");
    CHECK(heard->property("text").toString() == QStringLiteral("Audio: the monitor output."));
    click(win.view, toggle);
    CHECK(!r.model->on() && r.process->closed == 1);
    win.root()->setProperty("phoneShare", QVariant());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    int failed = 0;
    failed += off_at_start_and_on_shows_the_address();
    failed += a_new_address_is_asked_of_the_running_helper();
    failed += switching_off_closes_stdin_then_kills();
    failed += a_crash_turns_it_off_with_the_reason();
    failed += without_the_helper_nothing_starts();
    failed += the_window_in_main_qml();
    if (failed != 0) return 1;
    std::printf("ui phone share: ok\n");
    return 0;
}
