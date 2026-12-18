// SPDX-License-Identifier: LGPL-3.0-or-later

#include "settingsmanager.h"
#include "flogger.h"
#include "forestbus.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDebug>

#include "fstyleloader.h"
#include "menuanchor.h"

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    FLogger::install("settings");

    QString path = a.arguments().value(1);
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.interface()->registerService(QLatin1String(forestbus::settings.service),
                                         QDBusConnectionInterface::DontQueueService,
                                         QDBusConnectionInterface::DontAllowReplacement) != QDBusConnectionInterface::ServiceRegistered) {
        QDBusMessage call = forestbus::methodCall(forestbus::settings, QStringLiteral("OpenPage"),
                                                  {path, qEnvironmentVariable("XDG_ACTIVATION_TOKEN")});
        QDBusMessage reply = bus.call(call);
        if (reply.type() != QDBusMessage::ErrorMessage)
            return 0;
        qWarning() << "Forwarding to running instance failed:" << reply.errorMessage();
    }

    fstyleloader::apply("settings");
    a.installEventFilter(new menuanchor::MenuFilter(&a));

    SettingsManager w;
    w.set_initial_path(path);
    if (!bus.registerObject(QLatin1String(forestbus::settings.path), &w, QDBusConnection::ExportScriptableSlots))
        qCritical() << "Failed to register" << forestbus::settings.path << "on DBus:" << bus.lastError().message();
    w.show_window();

    return a.exec();
}
