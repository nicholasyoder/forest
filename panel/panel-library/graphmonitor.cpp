// SPDX-License-Identifier: LGPL-3.0-or-later

#include "graphmonitor.h"

#include <QMenu>
#include <QProcess>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

#include "graphmonitorconfig.h"
#include "miscutills.h"
#include "panelanchor.h"
#include "xdgactivation.h"

GraphMonitor::GraphMonitor(const QString &settingsApp) : settingsApp(settingsApp) {}

GraphMonitor::~GraphMonitor()
{
    delete pmenu;
}

void GraphMonitor::setupPlug(QBoxLayout *layout, QList<QAction *> itemlist)
{
    XdgActivation::instance();

    gwidget = new graphwidget;
    settings = new QSettings(QStringLiteral("Forest"), settingsApp, this);
    refreshTimer = new QTimer(this);
    connect(refreshTimer, &QTimer::timeout, this, &GraphMonitor::tick);

    auto *vlayout = new QVBoxLayout;
    vlayout->setContentsMargins(0, 0, 0, 0);
    vlayout->addWidget(gwidget);
    setLayout(vlayout);
    layout->addWidget(this);

    pmenu = new QMenu;
    pmenu->addActions(itemlist);

    connect(this, &panelbutton::leftclicked, this, &GraphMonitor::onActivated);
    connect(this, &panelbutton::rightclicked, this, [this] {
        popupMenuOnLauncher(pmenu, this, CenteredOnWidget);
    });

    loadSettings();
}

void GraphMonitor::closePlug()
{
    if (refreshTimer)
        refreshTimer->stop();
    close();
    deleteLater();
}

void GraphMonitor::reloadSettings()
{
    loadSettings();
}

void GraphMonitor::loadSettings()
{
    namespace cfg = graphmonitorconfig;
    settings->sync();

    const QColor backColor = miscutills::read_color(*settings, cfg::backgroundcolor,
                                                    cfg::backgroundcolor_default, cfg::backgroundopacity);
    const QList<QColor> seriesColors = loadSeriesSettings(*settings);
    gwidget->setupgraphs(seriesColors, backColor);
    gwidget->setFixedWidth(qMax(1, settings->value(cfg::width, cfg::width_default).toInt()));
    clickedCommand = settings->value(cfg::command).toString();
    refreshTimer->start(qMax(50, settings->value(cfg::updateinterval, cfg::updateinterval_default).toInt()));
}

void GraphMonitor::tick()
{
    const QList<qreal> values = sample();
    if (!values.isEmpty())
        gwidget->updategraph(values);
}

void GraphMonitor::onActivated()
{
    runCommand();
}

void GraphMonitor::runCommand()
{
    if (clickedCommand.isEmpty())
        return;
    QStringList args = QProcess::splitCommand(clickedCommand);
    if (args.isEmpty())
        return;
    const QString program = args.takeFirst();
    XdgActivation::instance()->request(this);
    XdgActivation::instance()->launch(program, args);
}
