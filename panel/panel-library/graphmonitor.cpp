// SPDX-License-Identifier: LGPL-3.0-or-later

#include "graphmonitor.h"

#include <QFileInfo>
#include <QIcon>
#include <QMenu>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

#include "graphmonitorconfig.h"
#include "miscutills.h"
#include "panelanchor.h"
#include "popup.h"
#include "xdgactivation.h"

GraphMonitor::GraphMonitor(const QString &settingsApp) : settingsApp(settingsApp) {}

GraphMonitor::~GraphMonitor()
{
    delete pmenu;
    delete m_popup;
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

    if (QWidget *popupContent = createPopupContent()) {
        auto *popupLayout = new QVBoxLayout;
        popupLayout->setContentsMargins(0, 0, 0, 0);
        popupLayout->setSpacing(6);
        popupLayout->addWidget(popupContent);

        commandButton = new QPushButton;
        commandButton->setObjectName(QStringLiteral("monitorCommandButton"));
        commandButton->setIcon(QIcon::fromTheme(QStringLiteral("utilities-system-monitor")));
        commandButton->setIconSize(QSize(16, 16));
        commandButton->hide();
        connect(commandButton, &QPushButton::clicked, this, [this] {
            runCommand();
            if (m_popup)
                m_popup->closepopup();
        });
        popupLayout->addWidget(commandButton);

        m_popup = new popup(popupLayout, this, CenteredOnWidget);
    }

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
    if (m_popup)
        m_popup->closepopup();
    close();
    deleteLater();
}

void GraphMonitor::reloadSettings()
{
    loadSettings();
}

bool GraphMonitor::isPopupVisible() const
{
    return m_popup && m_popup->isVisible();
}

void GraphMonitor::adjustPopupSize()
{
    if (m_popup && m_popup->isVisible())
        m_popup->adjustSize();
}

void GraphMonitor::loadSettings()
{
    namespace cfg = graphmonitorconfig;
    settings->sync();

    backColor = miscutills::read_color(*settings, cfg::backgroundcolor,
                                       cfg::backgroundcolor_default, cfg::backgroundopacity);
    const QList<QColor> seriesColors = loadSeriesSettings(*settings);
    gwidget->setupgraphs(seriesColors, backColor);
    gwidget->setFixedWidth(qMax(1, settings->value(cfg::width, cfg::width_default).toInt()));
    clickedCommand = settings->value(cfg::command).toString().trimmed();

    if (commandButton) {
        const QStringList args = QProcess::splitCommand(clickedCommand);
        if (args.isEmpty()) {
            commandButton->hide();
        } else {
            const QString label = tr("Open %1").arg(QFileInfo(args.first()).fileName());
            commandButton->setText(commandButton->icon().isNull() ? label : QStringLiteral("  ") + label);
            commandButton->setToolTip(clickedCommand);
            commandButton->show();
        }
        adjustPopupSize();
    }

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
    if (!m_popup) {
        runCommand();
        return;
    }
    if (m_popup->isVisible()) {
        m_popup->closepopup();
    } else {
        onPopupAboutToShow();
        m_popup->showpopup();
    }
}

void GraphMonitor::runCommand()
{
    if (clickedCommand.isEmpty())
        return;
    QStringList args = QProcess::splitCommand(clickedCommand);
    if (args.isEmpty())
        return;
    const QString program = args.takeFirst();
    QWidget *source = (m_popup && m_popup->isVisible()) ? static_cast<QWidget *>(m_popup)
                                                        : static_cast<QWidget *>(this);
    XdgActivation::instance()->request(source);
    XdgActivation::instance()->launch(program, args);
}
