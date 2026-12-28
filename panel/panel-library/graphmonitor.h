// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAPHMONITOR_H
#define GRAPHMONITOR_H

#include <QColor>
#include <QList>
#include <QString>

#include "graphwidget.h"
#include "panelbutton.h"
#include "panelpluginterface.h"

class QPushButton;
class QSettings;
class QTimer;
class popup;

// Shared base applet for scrolling usage graphs (CPU, memory, GPU, VRAM).
class GraphMonitor : public panelbutton, public PanelApplet
{
    Q_OBJECT

public:
    explicit GraphMonitor(const QString &instanceId, QWidget *parent = nullptr);
    ~GraphMonitor() override;

    // Call once after construction so virtual hooks dispatch to the subclass.
    void init(qreal scale = 1.0);

    QWidget *widget() override { return this; }
    void reloadSettings() override;
    void onPanelEdgeChanged(Qt::Edge edge, Qt::Orientation orientation) override;
    void onPanelScaleChanged(qreal scale) override;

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
    void applyLength(Qt::Orientation orientation);

    QString instanceId;
    QSettings *settings = nullptr;
    graphwidget *gwidget = nullptr;
    popup *m_popup = nullptr;
    QPushButton *commandButton = nullptr;
    QTimer *refreshTimer = nullptr;
    QColor backColor;
    QString clickedCommand;
    qreal panelScale = 1.0;
};

#endif // GRAPHMONITOR_H
