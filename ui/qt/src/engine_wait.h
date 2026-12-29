// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which engine sonora-ui runs on, and the wait for the real one. The engine
// opens its socket before it opens the audio device, and greets only after:
// a desktop start with a live socket waits on the same page as the kiosk.
//
// On a desktop, with no engine listening, the interface runs on the built-in
// fake engine and says so: handy to try it, and nobody there mistakes it for
// a studio. On the appliance (--kiosk) that fallback would be a control that
// lies: the fake's synthetic inputs move the meters as if the interface were
// patched, and an operator who boots before the engine is up would take a
// session on nothing. So the kiosk never falls back. It shows the wait,
// attaches the moment the engine's socket answers, and the fake engine is
// only ever the explicit --fake-engine, or --demo with no engine running.
// After the attach, SocketEngine's own reconnection follows an engine that
// systemd restarts, and the shell says the engine is away meanwhile.
#pragma once

#include <QObject>
#include <QString>
#include <functional>
#include <memory>
#include <string>

class QQuickView;

namespace sonora::client {
class SocketEngine;
}

namespace sonora::ui {

enum class EngineChoice {
    Fake,           // the built-in fake engine
    Socket,         // the engine listening now, which may still be starting
    WaitForSocket,  // the kiosk: wait for the real engine, however long
};

struct EngineChoiceInput {
    bool fake_engine = false;    // --fake-engine
    bool demo = false;           // --demo
    bool kiosk = false;          // --kiosk
    // --demo-on-engine: the demo may be loaded onto the engine at the
    // endpoint, which must be a throwaway one (the Load replaces its session
    // and every client sees it).
    bool demo_on_engine = false;
    bool endpoint_live = false;  // something accepts connections at the endpoint now
};

EngineChoice choose_engine(const EngineChoiceInput& in);

// The wait, as steps a timer drives on the GUI thread. Probe is cheap (is
// anything listening?); Attach connects and waits for the engine's Hello.
class EngineWaiter : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString endpoint READ endpoint CONSTANT)
    Q_PROPERTY(QString detail READ detail NOTIFY changed)
    Q_PROPERTY(int attempts READ attempts NOTIFY changed)

public:
    // NotYet: connected, no Hello so far. Away: no connection stands.
    enum class Attach { Attached, NotYet, Away, Refused };
    enum class Step { Attached, Waiting, Refused };
    using Probe = std::function<bool()>;
    // Refused only for what retrying cannot fix (another protocol version);
    // `why` is what to show either way.
    using Attacher = std::function<Attach(std::string& why)>;

    EngineWaiter(QString endpoint, Probe probe, Attacher attach, QObject* parent = nullptr);

    Step step();
    // Steps now and then every `period_ms` in a local event loop until the
    // engine is attached or refuses. `on_waiting` runs once, before the
    // loop, when the first step did not attach: where the page is shown, so
    // an engine already up never flashes it. Waiting only after stop().
    // `grace_steps` further steps pass first: an engine that only needs a
    // moment to open its device is waited for behind the splash.
    Step run(int period_ms, const std::function<void()>& on_waiting, int grace_steps = 0);
    // Ends run(): the operator closed the page.
    void stop();

    QString endpoint() const { return endpoint_; }
    QString detail() const { return detail_; }
    int attempts() const { return attempts_; }
    const QString& refusal() const { return refusal_; }

signals:
    void changed();
    void stopped();

private:
    void say(QString detail);

    QString endpoint_;
    Probe probe_;
    Attacher attach_;
    QString detail_;
    QString refusal_;
    int attempts_ = 0;
    // Each probe is a connection the engine has yet to accept; while one of
    // ours waits for its Hello, more would only fill its queue.
    bool connected_ = false;
    bool stopped_ = false;
};

// The attacher: a SocketEngine on `endpoint`, moved to `out` once it is
// greeted. Until then it is kept between steps, so each step blocks the page
// for `connect_timeout_ms` at most however long the engine takes to start.
EngineWaiter::Attacher socket_attacher(std::string endpoint, int connect_timeout_ms,
                                       std::unique_ptr<client::SocketEngine>& out);

// Loads EngineWaitPage.qml into `view`, bound to `waiter`. False, with the
// QML errors in `error`, if it did not load.
bool load_engine_wait_page(QQuickView& view, EngineWaiter& waiter, QString& error);

}  // namespace sonora::ui
