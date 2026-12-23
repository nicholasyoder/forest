// SPDX-License-Identifier: LGPL-3.0-or-later

#include "clock.h"
#include "clockconfig.h"
#include "panelconfig.h"

#include <QSettings>
#include <QVBoxLayout>

clockplug::clockplug(const QString &instanceId, QWidget *parent) : panelbutton(Text, parent), instanceId(instanceId)
{
    setText(QStringLiteral("12:00"));

    uptimer = new QTimer(this);
    uptimer->setSingleShot(true);
    connect(uptimer, &QTimer::timeout, this, &clockplug::updatetime);

    cwidget = new QCalendarWidget;
    auto *popuplayout = new QVBoxLayout;
    popuplayout->addWidget(cwidget);
    popupbox = new popup(popuplayout, this, CenteredOnWidget);

    loadsettings();

    connect(this, &panelbutton::leftclicked, this, &clockplug::showpopup);
}

clockplug::~clockplug()
{
    delete popupbox;
}

void clockplug::loadsettings()
{
    QSettings settings(QStringLiteral("Forest"), panelconfig::instanceSettings(instanceId));
    settings.sync();
    twelvehour = settings.value(clockconfig::twelvehour, clockconfig::twelvehour_default).toBool();
    showseconds = settings.value(clockconfig::showseconds, clockconfig::showseconds_default).toBool();
    time_format = QStringLiteral("h:mm");
    if (showseconds)
        time_format += QStringLiteral(":ss");
    if (twelvehour)
        time_format += QStringLiteral(" AP");
    updatetime();
}

void clockplug::updatetime()
{
    QDateTime now = QDateTime::currentDateTime();
    setText(now.time().toString(time_format));

    // Fire on the next second/minute boundary instead of polling at 1 Hz.
    const QTime t = now.time();
    uptimer->start(showseconds ? 1000 - t.msec() : (60 - t.second()) * 1000 - t.msec());

    // Also update calendar widget when the day changes
    QDate date = now.date();
    if (date != currentDate) {
        currentDate = date;
        cwidget->setSelectedDate(date);
    }
}
