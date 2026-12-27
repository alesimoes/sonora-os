// SPDX-License-Identifier: GPL-3.0-or-later
#include "instance_host.h"

#include <QQuickItem>
#include <QQuickView>
#include <QVariant>
#include <string>

#include "session_files.h"
#include "session_listing.h"
#include "session_model.h"

namespace sonora::ui {

namespace {

void bring_forward(QWindow& window, const QByteArray& token) {
    // Where Qt's Wayland plugin looks for it in requestActivate().
    if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token);
    window.setWindowStates(window.windowStates() & ~Qt::WindowMinimized);
    window.raise();
    window.requestActivate();
}

}  // namespace

bool open_handed_over(SessionModel& session, const QString& path,
                      const std::function<void(const QString&)>& ask) {
    if (path.isEmpty()) return false;
    const QString file = session_file_in(path);
    if (file == session.sessionFile()) return true;
    // A fresh engine reads as modified with nothing to lose.
    const bool fresh = session.engineIsFresh();
    if (session.dirty() && !fresh) {
        ask(file);
        return false;
    }
    std::string why;
    const bool restore = session.prefRestoreAutosave() && !is_backup_file(file);
    if (session.openSessionFile(file, fresh, why, restore)) return true;
    emit session.openNotice(file + QStringLiteral(" was not opened: ") + QString::fromStdString(why));
    return false;
}

InstanceHost::InstanceHost(QQuickView& view, SessionModel& session, const QString& engine_socket)
    : server_([&view, &session](const HandOver& what) {
          bring_forward(view, what.token);
          open_handed_over(session, what.file, [&view](const QString& file) {
              if (view.rootObject() == nullptr) return;
              QMetaObject::invokeMethod(view.rootObject(), "offerSession", Q_ARG(QVariant, QVariant(file)));
          });
      }) {
    server_.listen(instance_socket_path(engine_socket));
}

}  // namespace sonora::ui
