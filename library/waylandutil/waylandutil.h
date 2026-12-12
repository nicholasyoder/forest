// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FOREST_WAYLANDUTIL_H
#define FOREST_WAYLANDUTIL_H

namespace waylandutil {

// Leaked on purpose so Wayland proxies never outlive the display at exit.
// Static libs are linked per plugin module (RTLD_LOCAL), so this is one per
// module, not one per process — don't use it to share state across plugins.
template<class T>
T *global()
{
    static T *instance = new T;
    return instance;
}

// Tear down a stoppable Wayland manager (stop() -> finished event -> deleteLater).
// Detaches from any QObject parent so parent destruction can't free the proxy early.
template<class T>
void releaseExtension(T *extension)
{
    if (!extension)
        return;
    extension->setParent(nullptr);
    if (extension->isActive())
        extension->stop();
    else
        extension->deleteLater();
}

} // namespace waylandutil

#endif // FOREST_WAYLANDUTIL_H
