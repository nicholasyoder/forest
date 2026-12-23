// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SHORTCUTSINHIBITOR_H
#define SHORTCUTSINHIBITOR_H

#include <QWaylandClientExtension>

#include <memory>

#include "qwayland-keyboard-shortcuts-inhibit-unstable-v1.h"
#include "waylandutil.h"

class QWidget;

// Makes the compositor send its own hotkeys to a window while one is recorded.
// Does nothing where keyboard-shortcuts-inhibit isn't supported.
class ShortcutsInhibitor
    : public QWaylandClientExtensionTemplate<ShortcutsInhibitor,
                                             &QtWayland::zwp_keyboard_shortcuts_inhibit_manager_v1::destroy>,
      public QtWayland::zwp_keyboard_shortcuts_inhibit_manager_v1 {
    Q_OBJECT

public:
    // Binds asynchronously, so create it before it's needed.
    static ShortcutsInhibitor *instance();

    void inhibit(QWidget *widget);
    void release();

private:
    friend ShortcutsInhibitor *waylandutil::global<ShortcutsInhibitor>();
    ShortcutsInhibitor();

    // One at a time: a second for the same surface is a protocol error.
    struct ::zwp_keyboard_shortcuts_inhibitor_v1 *inhibitor = nullptr;
};

#endif // SHORTCUTSINHIBITOR_H
