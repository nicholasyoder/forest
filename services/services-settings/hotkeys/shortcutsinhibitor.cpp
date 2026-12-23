// SPDX-License-Identifier: LGPL-3.0-or-later

#include "shortcutsinhibitor.h"

#include <QGuiApplication>
#include <QWidget>
#include <QWindow>
#include <qguiapplication_platform.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

ShortcutsInhibitor *ShortcutsInhibitor::instance(){
    return waylandutil::global<ShortcutsInhibitor>();
}

ShortcutsInhibitor::ShortcutsInhibitor() : QWaylandClientExtensionTemplate(1) {}

void ShortcutsInhibitor::inhibit(QWidget *widget){
    release();
    auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    QWindow *window = widget->window()->windowHandle();
    auto *wayland_window = window ? dynamic_cast<QtWaylandClient::QWaylandWindow *>(window->handle()) : nullptr;
    if (!isActive() || !app || !app->seat() || !wayland_window || !wayland_window->wlSurface())
        return;
    inhibitor = inhibit_shortcuts(wayland_window->wlSurface(), app->seat());
}

void ShortcutsInhibitor::release(){
    if (inhibitor)
        zwp_keyboard_shortcuts_inhibitor_v1_destroy(inhibitor);
    inhibitor = nullptr;
}
