// SPDX-License-Identifier: LGPL-3.0-or-later

#include "displaypowerservice.h"

#include "displaypower.h"
#include "forestbus.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDebug>

DisplayPowerService::DisplayPowerService(DisplayPower *power, QObject *parent)
    : QObject(parent)
    , m_power(power)
{
    if (!power->isValid())
        return;
    connect(power, &DisplayPower::displaysOffChanged, this, &DisplayPowerService::DisplaysOffChanged);
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QLatin1String(forestbus::display_power.path), this,
                            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals))
        qCritical() << "Failed to register" << forestbus::display_power.path << "on DBus:" << bus.lastError().message();
    if (!bus.registerService(QLatin1String(forestbus::display_power.service)))
        qWarning() << "Couldn't own" << forestbus::display_power.service << ":" << bus.lastError().message();
}

bool DisplayPowerService::DisplaysOff() const
{
    return m_power->displaysOff();
}
