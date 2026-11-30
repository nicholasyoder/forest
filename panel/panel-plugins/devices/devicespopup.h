// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef DEVICESPOPUP_H
#define DEVICESPOPUP_H

#include "mountitem.h"

#include <QList>
#include <QWidget>

class QLabel;
class QScrollArea;
class QVBoxLayout;

class DevicesPopup : public QWidget {
    Q_OBJECT

public:
    explicit DevicesPopup(QWidget *parent = nullptr);

    void setItems(const QList<mounts::MountItem> &items);

signals:
    void openRequested(const QString &id);
    void mountRequested(const QString &id);
    void unmountRequested(const QString &id);
    void ejectRequested(const QString &id);

private:
    void addSectionHeader(const QString &title);
    void addRow(const mounts::MountItem &item);

    QScrollArea *m_scroll = nullptr;
    QWidget *m_listContainer = nullptr;
    QVBoxLayout *m_listLayout = nullptr;
    QLabel *m_emptyLabel = nullptr;
};

#endif // DEVICESPOPUP_H
