// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MOUNTSSERVICE_H
#define MOUNTSSERVICE_H

#include "mountitem.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

class MountProvider;

class MountsService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.mounts")

public:
    explicit MountsService(QObject *parent = nullptr);
    ~MountsService() override;

    void setup();

public slots:
    Q_SCRIPTABLE QString listItems() const;
    Q_SCRIPTABLE void mount(const QString &id);
    Q_SCRIPTABLE void unmount(const QString &id);
    Q_SCRIPTABLE void eject(const QString &id);
    Q_SCRIPTABLE void open(const QString &id, const QString &activationToken);

signals:
    Q_SCRIPTABLE void itemsChanged();
    Q_SCRIPTABLE void operationFinished(const QString &id, const QString &op, bool ok, const QString &error);

private:
    void addProvider(MountProvider *provider);
    MountProvider *providerFor(const QString &id) const;
    bool findItem(const QString &id, mounts::MountItem *out) const;
    void launchItem(const mounts::MountItem &item, const QString &activationToken) const;
    void onOperationFinished(const QString &id, const QString &op, bool ok, const QString &error);
    static void sendNotification(const QString &summary, const QString &body, const QString &icon);

    QList<MountProvider *> m_providers;
    QHash<QString, QString> m_pendingOpen; // id -> activationToken
    QHash<QString, QString> m_opNames;     // id -> display name captured before eject/unmount
};

#endif // MOUNTSSERVICE_H
