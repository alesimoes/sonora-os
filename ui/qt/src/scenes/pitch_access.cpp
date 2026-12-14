// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pitch editor's entries where the plug-ins are (ADR-0360):
//   "edit-pitch-menu"  the region's right-click menu;
//   "edit-pitch-menu-off"  the same, greyed with its reason;
//   "mix-pitch-menu"   an insert slot's menu and the "Pitch" marker.
// The demo engine has no pitch.tune, so a stand-in controller states what an
// engine with it would answer.
#include <QMetaObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QUrl>
#include <cstdio>

#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

QQuickItem* item_named(QQuickItem* item, const char* name) {
    if (item->objectName() == QLatin1String(name)) return item;
    for (QQuickItem* child : item->childItems()) {
        if (QQuickItem* found = item_named(child, name)) return found;
    }
    return nullptr;
}

bool stand_in(ShotContext& c, const char* why) {
    QQmlComponent comp(c.view.engine());
    comp.setData(QByteArray("import QtQml\nQtObject {\n"
                            "  property var tunedTracks: [0]\n"
                            "  property string why\n"
                            "  function available() { return true }\n"
                            "  function offeredFor(t) { return true }\n"
                            "  function disabledReasonFor(t) { return why }\n"
                            "  function reopen(t) {}\n"
                            "  function aimAt(r) {}\n}\n"),
                 QUrl());
    QObject* panel = comp.create();
    if (panel == nullptr) {
        std::fprintf(stderr, "sonora-ui: pitch scene: %s\n", qPrintable(comp.errorString()));
        return false;
    }
    panel->setParent(c.view.rootObject());
    panel->setProperty("why", QString::fromUtf8(why));
    return c.view.rootObject()->setProperty("pitchPanel", QVariant::fromValue(panel));
}

void region_menu(ShotContext& c, const char* why) {
    if (!stand_in(c, why)) return;
    if (QQuickItem* menu = item_named(c.view.rootObject(), "pitchMenu")) {
        QMetaObject::invokeMethod(menu, "showRegion", Q_ARG(QVariant, 0), Q_ARG(QVariant, "1"),
                                  Q_ARG(QVariant, 420.0), Q_ARG(QVariant, 90.0));
    }
}

void region_menu_on(ShotContext& c) { region_menu(c, ""); }
void region_menu_off(ShotContext& c) {
    region_menu(c, "Select a region on this track to edit its pitch");
}

void slot_menu(ShotContext& c) {
    if (!stand_in(c, "")) return;
    if (QQuickItem* menu = item_named(c.view.rootObject(), "insertMenu")) {
        QMetaObject::invokeMethod(menu, "show", Q_ARG(QVariant, 0), Q_ARG(QVariant, 0),
                                  Q_ARG(QVariant, 90.0), Q_ARG(QVariant, 200.0));
    }
}

ShotScene scene(const char* name, const char* window, void (*apply)(ShotContext&)) {
    ShotScene s;
    s.name = QString::fromLatin1(name);
    s.window = QString::fromLatin1(window);
    s.take = false;
    s.apply = apply;
    return s;
}

const ShotRegistrar region{scene("edit-pitch-menu", "edit", region_menu_on)};
const ShotRegistrar greyed{scene("edit-pitch-menu-off", "edit", region_menu_off)};
const ShotRegistrar inserts{scene("mix-pitch-menu", "mix", slot_menu)};

}  // namespace
}  // namespace sonora::ui
