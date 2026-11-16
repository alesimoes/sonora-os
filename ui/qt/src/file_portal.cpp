// SPDX-License-Identifier: GPL-3.0-or-later
#include "file_portal.h"

#ifdef SONORA_UI_HAS_DBUS
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#endif

namespace sonora::ui {

bool system_file_dialog_available(bool kiosk) {
    if (kiosk) return false;
#ifdef SONORA_UI_HAS_DBUS
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || bus.interface() == nullptr) return false;
    const QString portal = QStringLiteral("org.freedesktop.portal.Desktop");
    if (bus.interface()->isServiceRegistered(portal).value()) return true;
    // A portal is started on demand: listed as activatable, not yet running.
    return bus.interface()->activatableServiceNames().value().contains(portal);
#else
    return false;  // no way to ask: the browser we draw is the honest choice
#endif
}

}  // namespace sonora::ui
