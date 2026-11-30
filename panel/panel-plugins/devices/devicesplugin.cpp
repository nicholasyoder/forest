// SPDX-License-Identifier: LGPL-3.0-or-later

#include "devicesplugin.h"
#include "devicesconfig.h"
#include "devicespopup.h"
#include "panelanchor.h"
#include "xdgactivation.h"

#include <QAction>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QMenu>
#include <QSettings>
#include <QSignalBlocker>
#include <QVBoxLayout>

DevicesPlugin::DevicesPlugin() : panelbutton(Icon) {}

DevicesPlugin::~DevicesPlugin() {
    delete m_menu;
    delete m_popup;
}

void DevicesPlugin::setupPlug(QBoxLayout *layout, QList<QAction *> itemlist) {
    layout->addWidget(this);

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    m_hideWhenEmpty = settings.value(QLatin1String(devicesconfig::hide_when_empty),
                                     devicesconfig::hide_when_empty_default).toBool();
    m_showInternal = settings.value(QLatin1String(devicesconfig::show_internal),
                                    devicesconfig::show_internal_default).toBool();

    m_menu = new QMenu;
    m_menu->addActions(itemlist);

    QAction *mountSettingsAction = m_menu->addAction(
        QIcon::fromTheme(QStringLiteral("drive-harddisk")), tr("Mount Settings"));
    connect(mountSettingsAction, &QAction::triggered, this, [] {
        XdgActivation::instance()->launch(QStringLiteral("forest-settings"),
                                          {QLatin1String(mounts::settings_path)});
    });
    XdgActivation::instance()->watch(mountSettingsAction);

    m_menu->addSeparator();

    m_hideEmptyAction = m_menu->addAction(tr("Hide when empty"));
    m_hideEmptyAction->setCheckable(true);
    m_hideEmptyAction->setChecked(m_hideWhenEmpty);
    connect(m_hideEmptyAction, &QAction::toggled, this, [this](bool checked) {
        m_hideWhenEmpty = checked;
        QSettings s(QStringLiteral("Forest"), QStringLiteral("Forest"));
        s.setValue(QLatin1String(devicesconfig::hide_when_empty), m_hideWhenEmpty);
        applyItems();
    });

    m_showInternalAction = m_menu->addAction(tr("Show internal drives"));
    m_showInternalAction->setCheckable(true);
    m_showInternalAction->setChecked(m_showInternal);
    connect(m_showInternalAction, &QAction::toggled, this, [this](bool checked) {
        m_showInternal = checked;
        QSettings s(QStringLiteral("Forest"), QStringLiteral("Forest"));
        s.setValue(QLatin1String(devicesconfig::show_internal), m_showInternal);
        applyItems();
    });

    m_content = new DevicesPopup;
    connect(m_content, &DevicesPopup::openRequested, this, &DevicesPlugin::onOpenRequested);
    connect(m_content, &DevicesPopup::mountRequested, this, &DevicesPlugin::onMountRequested);
    connect(m_content, &DevicesPopup::unmountRequested, this, &DevicesPlugin::onUnmountRequested);
    connect(m_content, &DevicesPopup::ejectRequested, this, &DevicesPlugin::onEjectRequested);

    auto *popupLayout = new QVBoxLayout;
    popupLayout->setContentsMargins(0, 0, 0, 0);
    popupLayout->addWidget(m_content);
    m_popup = new popup(popupLayout, this, CenteredOnWidget);

    connect(this, &panelbutton::leftclicked, this, &DevicesPlugin::togglePopup);
    connect(this, &panelbutton::rightclicked, this, [this] {
        popupMenuOnLauncher(m_menu, this, CenteredOnWidget);
    });

    updateIcon();
    applyItems();

    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(QLatin1String(mounts::dbus_service),
                QLatin1String(mounts::dbus_path),
                QLatin1String(mounts::dbus_interface),
                QStringLiteral("itemsChanged"),
                this, SLOT(refresh()));

    m_watcher = new QDBusServiceWatcher(
        QLatin1String(mounts::dbus_service), bus,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &DevicesPlugin::refresh);

    XdgActivation::instance();
    refresh();
}

void DevicesPlugin::reloadSettings() {
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    m_hideWhenEmpty = settings.value(QLatin1String(devicesconfig::hide_when_empty),
                                     devicesconfig::hide_when_empty_default).toBool();
    m_showInternal = settings.value(QLatin1String(devicesconfig::show_internal),
                                    devicesconfig::show_internal_default).toBool();
    if (m_hideEmptyAction) {
        const QSignalBlocker blocker(m_hideEmptyAction);
        m_hideEmptyAction->setChecked(m_hideWhenEmpty);
    }
    if (m_showInternalAction) {
        const QSignalBlocker blocker(m_showInternalAction);
        m_showInternalAction->setChecked(m_showInternal);
    }
    applyItems();
}

void DevicesPlugin::changeEvent(QEvent *event) {
    if (event->type() == QEvent::ThemeChange) {
        updateIcon();
        applyItems();
    }
    panelbutton::changeEvent(event);
}

void DevicesPlugin::updateIcon() {
    static const QStringList candidates = {
        QStringLiteral("drive-removable-media"),
        QStringLiteral("drive-removable-media-usb"),
        QStringLiteral("drive-harddisk"),
        QStringLiteral("drive-removable-media-symbolic")
    };
    for (const QString &name : candidates) {
        if (QIcon::hasThemeIcon(name)) {
            setIcon(QIcon::fromTheme(name));
            return;
        }
    }
    setIcon(QIcon());
}

void DevicesPlugin::refresh() {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(mounts::dbus_service),
        QLatin1String(mounts::dbus_path),
        QLatin1String(mounts::dbus_interface),
        QStringLiteral("listItems"));

    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        w->deleteLater();
        if (reply.isValid())
            m_allItems = mounts::fromJson(reply.value());
        else
            m_allItems.clear();
        applyItems();
    });
}

void DevicesPlugin::applyItems() {
    QList<mounts::MountItem> visible;
    int connectedCount = 0;
    for (const mounts::MountItem &it : std::as_const(m_allItems)) {
        if (it.kind == QLatin1String("system")) {
            if (m_showInternal) {
                visible.append(it);
                if (it.mounted)
                    ++connectedCount;
            }
            continue;
        }
        if (m_showInternal || it.removable || it.isNetwork() || it.saved) {
            visible.append(it);
            if (it.mounted || !it.saved)
                ++connectedCount;
        }
    }

    if (visible.isEmpty())
        setToolTip(tr("No devices connected"));
    else if (connectedCount > 0)
        setToolTip(connectedCount == 1 ? tr("1 device connected")
                                       : tr("%1 devices connected").arg(connectedCount));
    else
        setToolTip(visible.size() == 1 ? tr("1 saved share")
                                       : tr("%1 saved shares").arg(visible.size()));

    setVisible(!m_hideWhenEmpty || !visible.isEmpty());

    if (m_content) {
        m_content->setItems(visible);
        if (m_popup && m_popup->isVisible())
            m_popup->adjustSize();
    }
}

void DevicesPlugin::togglePopup() {
    if (!m_popup)
        return;
    if (m_popup->isVisible()) {
        m_popup->closepopup();
    } else {
        refresh();
        m_popup->showpopup();
    }
}

void DevicesPlugin::onOpenRequested(const QString &id) {
    QWidget *source = (m_popup && m_popup->isVisible()) ? static_cast<QWidget *>(m_popup)
                                                        : static_cast<QWidget *>(this);
    XdgActivation::instance()->requestToken(source, [id](const QString &token) {
        callOpen(id, token);
    });
    if (m_popup)
        m_popup->closepopup();
}

void DevicesPlugin::onMountRequested(const QString &id) {
    callAction(QStringLiteral("mount"), id);
}

void DevicesPlugin::onUnmountRequested(const QString &id) {
    callAction(QStringLiteral("unmount"), id);
}

void DevicesPlugin::onEjectRequested(const QString &id) {
    callAction(QStringLiteral("eject"), id);
}

void DevicesPlugin::callAction(const QString &method, const QString &id) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(mounts::dbus_service),
        QLatin1String(mounts::dbus_path),
        QLatin1String(mounts::dbus_interface),
        method);
    msg << id;
    QDBusConnection::sessionBus().asyncCall(msg);
}

void DevicesPlugin::callOpen(const QString &id, const QString &token) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(mounts::dbus_service),
        QLatin1String(mounts::dbus_path),
        QLatin1String(mounts::dbus_interface),
        QStringLiteral("open"));
    msg << id << token;
    QDBusConnection::sessionBus().asyncCall(msg);
}
