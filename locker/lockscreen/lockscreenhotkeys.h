// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef LOCKSCREENHOTKEYS_H
#define LOCKSCREENHOTKEYS_H

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

#include <optional>

#include "hotkeyconfig.h"

class QTimer;

// Intercepts lock-screen-allowed [hotkeys] entries at the QWindow boundary.
class LockScreenHotkeys : public QObject {
    Q_OBJECT
public:
    explicit LockScreenHotkeys(QObject *parent = nullptr);
    ~LockScreenHotkeys() override;

    void releaseAll();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Entry {
        QString id;
        ParsedTrigger trigger;
        std::optional<DBusHotkeyAction> dbusAction;
        QString command;
        int repeatIntervalMs = 0;
    };
    struct HeldKey {
        QTimer *repeatTimer = nullptr;
        QTimer *capTimer = nullptr;
    };

    void load();
    void runEntry(const Entry &entry);
    void releaseKey(quint32 keyId);

    QList<Entry> m_entries;
    QHash<quint32, HeldKey> m_held;
};

#endif // LOCKSCREENHOTKEYS_H
