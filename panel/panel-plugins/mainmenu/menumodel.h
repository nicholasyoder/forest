// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MENUMODEL_H
#define MENUMODEL_H

#include <QAbstractListModel>
#include <QHash>
#include <QIcon>
#include <QPointer>

#include <qt6xdg/XdgDesktopFile>

struct MenuEntry
{
    enum Kind { Category, App, SettingsPage, Window, Calculation };

    Kind kind = App;
    QString key;    // unique within a list: desktop file ID, settings page path, ...
    QString text;
    QString detail; // dimmed, at the right edge
    QIcon icon;     // null for apps: looked up from file once painted
    XdgDesktopFile file;      // App
    QPointer<QObject> window; // Window: the ForeignToplevelHandle
};

class MenuModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Role { DetailRole = Qt::UserRole };

    using QAbstractListModel::QAbstractListModel;

    // Updates row by row when few rows differ, so unchanged ones aren't touched.
    void setEntries(const QList<MenuEntry> &entries);
    // Null if row is out of range.
    const MenuEntry *entry(int row) const;
    // Call when installed apps changed.
    void clearIconCache() { m_appIcons.clear(); }

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

private:
    QList<MenuEntry> m_entries;
    mutable QHash<QString, QIcon> m_appIcons;
};

#endif // MENUMODEL_H
