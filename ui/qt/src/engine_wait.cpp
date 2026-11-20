// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine_wait.h"

#include <QColor>
#include <QEventLoop>
#include <QQmlContext>
#include <QQuickView>
#include <QTimer>
#include <QUrl>
#include <utility>

#include "sonora/client/socket_engine.h"
#include "theme.h"

namespace sonora::ui {

EngineChoice choose_engine(const EngineChoiceInput& in) {
    if (in.fake_engine) return EngineChoice::Fake;
    // A demo is a Load of synthetic regions: sent to a live engine it
    // replaces the session someone has open (2026-11-20, the owner's session).
    // So it never reaches one unless asked for by name.
    if (in.demo && !in.demo_on_engine) return EngineChoice::Fake;
    // A demo asked for on the appliance is still a demo; anything else
    // there waits for the engine, however long it takes to come.
    if (in.kiosk && !in.demo) return EngineChoice::WaitForSocket;
    return in.endpoint_live ? EngineChoice::Socket : EngineChoice::Fake;
}

EngineWaiter::EngineWaiter(QString endpoint, Probe probe, Attacher attach, QObject* parent)
    : QObject(parent),
      endpoint_(std::move(endpoint)),
      probe_(std::move(probe)),
      attach_(std::move(attach)) {}

void EngineWaiter::say(QString detail) {
    detail_ = std::move(detail);
    emit changed();
}

EngineWaiter::Step EngineWaiter::step() {
    ++attempts_;
    if (endpoint_.isEmpty()) {
        say(QStringLiteral("This system has no engine control socket, so no engine can be reached."));
        return Step::Waiting;
    }
    if (!probe_()) {
        say(QStringLiteral("No engine is listening at %1 yet.").arg(endpoint_));
        return Step::Waiting;
    }
    std::string why;
    switch (attach_(why)) {
        case Attach::Attached: say(QString()); return Step::Attached;
        case Attach::Refused:
            refusal_ = QString::fromStdString(why);
            say(refusal_);
            return Step::Refused;
        case Attach::NotYet: break;
    }
    say(QStringLiteral("The engine at %1 is starting: %2")
            .arg(endpoint_, QString::fromStdString(why)));
    return Step::Waiting;
}

EngineWaiter::Step EngineWaiter::run(int period_ms, const std::function<void()>& on_waiting) {
    Step s = step();
    if (s != Step::Waiting) return s;
    if (on_waiting) on_waiting();
    QEventLoop loop;
    QTimer timer;
    timer.setInterval(period_ms);
    QObject::connect(&timer, &QTimer::timeout, &loop, [this, &s, &loop]() {
        s = step();
        if (s != Step::Waiting) loop.quit();
    });
    timer.start();
    loop.exec();
    return s;
}

EngineWaiter::Attacher socket_attacher(std::string endpoint, int connect_timeout_ms,
                                       std::unique_ptr<client::SocketEngine>& out) {
    return [endpoint = std::move(endpoint), connect_timeout_ms, &out](std::string& why) {
        client::SocketEngine::Options so;
        so.endpoint = endpoint;
        so.connect_timeout_ms = connect_timeout_ms;
        auto s = std::make_unique<client::SocketEngine>(so);
        if (s->connect(why)) {
            out = std::move(s);
            return EngineWaiter::Attach::Attached;
        }
        return s->refused_version() ? EngineWaiter::Attach::Refused : EngineWaiter::Attach::NotYet;
    };
}

bool load_engine_wait_page(QQuickView& view, EngineWaiter& waiter, QString& error) {
    view.setColor(QColor::fromRgba(theme::kWindow));
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.rootContext()->setContextProperty(QStringLiteral("engineWait"), &waiter);
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/EngineWaitPage.qml")));
    if (view.status() != QQuickView::Error) return true;
    for (const auto& e : view.errors()) {
        if (!error.isEmpty()) error += QLatin1Char('\n');
        error += e.toString();
    }
    return false;
}

}  // namespace sonora::ui
