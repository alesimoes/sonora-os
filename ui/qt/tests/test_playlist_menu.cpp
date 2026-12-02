// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Playlist menu (PlaylistMenu.qml on MenuPopup.qml/MenuList.qml) in the real
// Main.qml, in the Edit menu's layout: it stays inside the window at 1080p
// and at a small 720p window, every command row of the old list is there,
// the row count is the old item count, and Esc gives the keys back.

#include "menu_fixture.h"

using namespace menu_test;

namespace {

int run(int w, int h) {
    Window win;
    CHECK(win.open(w, h));
    QQuickItem* menu = named(win.root(), QStringLiteral("playlistMenu"));
    CHECK(menu != nullptr && !menu->isVisible());
    CHECK(show_menu(menu, "showFor", 1));
    if (int rc = check_layout(win, QStringLiteral("playlistMenu"), QStringLiteral("playlistMenuPanel"),
                              {QStringLiteral("playlistNew"), QStringLiteral("playlistDuplicate"), QStringLiteral("playlistRename"), QStringLiteral("playlistDeleteUnused"), QStringLiteral("playlistChoose0")},
                              {QStringLiteral("playlistChoose1"), QStringLiteral("playlistChoose2"), QStringLiteral("playlistSplitStems"), QStringLiteral("playlistEditPitch")})) return rc;
    return close_with_escape(win, QStringLiteral("playlistMenu"));
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (run(1920, 1080)) return 1;
    if (run(1280, 720)) return 1;
    std::printf("ui playlist menu: ok\n");
    return 0;
}
