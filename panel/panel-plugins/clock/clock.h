// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CLOCK_H
#define CLOCK_H

#include <QCalendarWidget>
#include <QDateTime>
#include <QTimer>

#include "panelbutton.h"
#include "panelpluginterface.h"
#include "popup.h"

class clockplug : public panelbutton, public PanelApplet {
    Q_OBJECT

public:
    explicit clockplug(const PanelAppletContext &context, QWidget *parent = nullptr);
    ~clockplug() override;

    QWidget *widget() override { return this; }
    void reloadSettings() override { loadsettings(); }
    void onPanelEdgeChanged(Qt::Edge edge, Qt::Orientation orientation) override;

protected:
    QSize textSizeHint() const override;

private slots:
    void loadsettings();
    void updatetime();
    void showpopup() { popupbox->showpopup(); }

private:
    QString instanceId;
    Qt::Orientation orientation;
    bool twelvehour = false;
    bool showseconds = false;
    QString time_format = "h:mm";
    QDate currentDate;
    QCalendarWidget *cwidget = nullptr;
    popup *popupbox = nullptr;
    QTimer *uptimer = nullptr;
};

class ClockFactory : public QObject, public PanelAppletFactory {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "clock.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) override {
        return new clockplug(context, parent);
    }
};

#endif // CLOCK_H
