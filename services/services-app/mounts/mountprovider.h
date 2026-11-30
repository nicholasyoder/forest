// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MOUNTPROVIDER_H
#define MOUNTPROVIDER_H

#include "mountitem.h"

#include <QList>
#include <QObject>
#include <QString>

class MountProvider : public QObject {
    Q_OBJECT

public:
    explicit MountProvider(QObject *parent = nullptr) : QObject(parent) {}
    ~MountProvider() override = default;

    virtual QString prefix() const = 0;
    virtual QList<mounts::MountItem> items() const = 0;
    virtual void mount(const QString &id) = 0;
    virtual void unmount(const QString &id) = 0;
    virtual void eject(const QString &id) = 0;

signals:
    void itemsChanged();
    // Empty error on !ok means the user cancelled the operation.
    void operationFinished(const QString &id, const QString &op, bool ok, const QString &error);
};

#endif // MOUNTPROVIDER_H
