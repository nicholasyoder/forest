// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MOUNTSPAGE_H
#define MOUNTSPAGE_H

#include "mountitem.h"
#include "mountsconfig.h"
#include "settings_plugin_interface.h"

#include <QList>
#include <QObject>
#include <QString>

class QLabel;
class QVBoxLayout;
class QWidget;

class MountsPage : public QObject {
    Q_OBJECT

public:
    MountsPage();
    ~MountsPage() override = default;

    settings_page *get_settings_item() { return m_page; }

private slots:
    void refreshAll();
    void refreshItems();
    void refreshConfig();

private:
    void finishRefresh();
    void rebuildDrives();
    void rebuildShares();
    void updateServiceBanner();

    void onConfigureDrive(const mounts::MountItem &item);
    void onSetDriveRemount(const QString &uuid, bool enabled, const QString &name, const QString &icon);
    void onSetDriveMountPoint(const QString &id, const QString &uuid, const QString &mountPoint);
    void onAddShare(const mounts::SavedShare &initial = {});
    void onAddSshfs(const mounts::SavedSshfs &initial);
    void onEditShare(const mounts::SavedShare &share);
    void onEditSshfs(const mounts::SavedSshfs &entry);
    void onSaveShare(const QString &id, const QString &name, const QString &uri, bool mountAtLogin,
                     const QString &removeSshfsId = {});
    void onSaveSshfs(const QString &id, const mounts::SavedSshfs &entry,
                     const QString &removeShareId = {});
    void onRemoveShare(const mounts::SavedShare &share);
    void onRemoveSshfs(const mounts::SavedSshfs &entry);
    void removeEntrySilently(const QString &method, const QString &id);
    QStringList usedSshfsMountPoints(const QString &excludeId = {}) const;
    void onOpenItem(const QString &id);
    void callMountAction(const QString &method, const QString &id);

    settings_page *m_page = nullptr;

    QLabel *m_serviceBanner = nullptr;
    QWidget *m_drivesContainer = nullptr;
    QVBoxLayout *m_drivesLayout = nullptr;
    QWidget *m_sharesContainer = nullptr;
    QVBoxLayout *m_sharesLayout = nullptr;

    QList<mounts::MountItem> m_items;
    mounts::MountsConfig m_config;
    bool m_serviceReachable = true;
    int m_inFlightRefreshes = 0;
    quint64 m_itemsSeq = 0;
    quint64 m_configSeq = 0;
    QString m_pendingFlashKey;
    bool m_pendingFlashError = false;
};

#endif // MOUNTSPAGE_H
