// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAPHMONITOR_H
#define GRAPHMONITOR_H

#include <QColor>
#include <QList>
#include <QString>

#include "graphwidget.h"
#include "panelbutton.h"
#include "panelpluginterface.h"

class QMenu;
class QPushButton;
class QSettings;
class QTimer;
class popup;

// Shared base applet for scrolling usage graphs (CPU, memory, ...).
class GraphMonitor : public panelbutton, public panelpluginterface
{
    Q_OBJECT
    Q_INTERFACES(panelpluginterface)

public:
    explicit GraphMonitor(const QString &settingsApp);
    ~GraphMonitor() override;

    void setupPlug(QBoxLayout *layout, QList<QAction *> itemlist) override;
    void closePlug() override;
    void reloadSettings() override;

protected:
    // Read subclass settings and return one color per series to plot.
    virtual QList<QColor> loadSeriesSettings(const QSettings &settings) = 0;
    // Return one 0..1 reading per series, or empty to skip this tick.
    virtual QList<qreal> sample() = 0;
    virtual QWidget *createPopupContent() { return nullptr; }
    virtual void onPopupAboutToShow() {}
    virtual void onActivated();

    void runCommand();
    graphwidget *graph() const { return gwidget; }
    QColor backgroundColor() const { return backColor; }
    bool isPopupVisible() const;
    void adjustPopupSize();

private slots:
    void loadSettings();
    void tick();

private:
    QString settingsApp;
    QSettings *settings = nullptr;
    graphwidget *gwidget = nullptr;
    QMenu *pmenu = nullptr;
    popup *m_popup = nullptr;
    QPushButton *commandButton = nullptr;
    QTimer *refreshTimer = nullptr;
    QColor backColor;
    QString clickedCommand;
};

#endif // GRAPHMONITOR_H
