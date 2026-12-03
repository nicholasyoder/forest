// SPDX-License-Identifier: LGPL-3.0-or-later

#include "clipboardplugin.h"
#include "clipboardpopup.h"
#include "panelanchor.h"
#include "xdgactivation.h"

#include <QAction>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QKeyEvent>
#include <QMenu>
#include <QSettings>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QDBusMessage serviceCall(const QString &method, const QVariantList &args = {}) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(clipboardconfig::dbus_service),
        QLatin1String(clipboardconfig::dbus_path),
        QLatin1String(clipboardconfig::dbus_interface),
        method);
    if (!args.isEmpty())
        msg.setArguments(args);
    return msg;
}

} // namespace

ClipboardPlugin::ClipboardPlugin() : panelbutton(Icon) {}

ClipboardPlugin::~ClipboardPlugin() {
    QDBusConnection::sessionBus().unregisterObject(QLatin1String(clipboardconfig::panel_dbus_path));
    delete m_menu;
    delete m_popup;
}

void ClipboardPlugin::setupPlug(QBoxLayout *layout, QList<QAction *> itemlist) {
    layout->addWidget(this);
    loadAppletSettings();

    m_menu = new QMenu;
    m_menu->addActions(itemlist);

    QAction *historySettingsAction = m_menu->addAction(
        QIcon::fromTheme(QStringLiteral("edit-paste")), tr("History Settings"));
    connect(historySettingsAction, &QAction::triggered, this, [] {
        XdgActivation::instance()->launch(QStringLiteral("forest-settings"),
                                          {QLatin1String(clipboardconfig::service_settings_path)});
    });
    XdgActivation::instance()->watch(historySettingsAction);

    m_menu->addSeparator();

    m_pauseAction = m_menu->addAction(tr("Pause recording"));
    m_pauseAction->setCheckable(true);
    connect(m_pauseAction, &QAction::toggled, this, [this](bool paused) {
        callService(QStringLiteral("setPaused"), {paused});
    });

    m_clearAction = m_menu->addAction(
        QIcon::fromTheme(QStringLiteral("edit-clear-history"), QIcon::fromTheme(QStringLiteral("edit-clear"))),
        tr("Clear history"));
    connect(m_clearAction, &QAction::triggered, this, [this] {
        callService(QStringLiteral("clear"));
    });

    m_content = new ClipboardPopup;
    connect(m_content, &ClipboardPopup::searchChanged, this, &ClipboardPlugin::refresh);
    connect(m_content, &ClipboardPopup::selectRequested, this, [this](const QString &id) {
        callService(QStringLiteral("selectItem"), {id});
        hide();
    });
    connect(m_content, &ClipboardPopup::pinRequested, this, [this](const QString &id, bool pinned) {
        callService(QStringLiteral("setPinned"), {id, pinned});
    });
    connect(m_content, &ClipboardPopup::removeRequested, this, [this](const QString &id) {
        callService(QStringLiteral("removeItem"), {id});
    });
    connect(m_content, &ClipboardPopup::clearRequested, this, [this] {
        callService(QStringLiteral("clear"));
    });
    connect(m_content, &ClipboardPopup::pauseToggled, this, [this](bool paused) {
        callService(QStringLiteral("setPaused"), {paused});
    });
    connect(m_content, &ClipboardPopup::closeRequested, this, &ClipboardPlugin::hide);

    auto *popupLayout = new QVBoxLayout;
    popupLayout->setContentsMargins(0, 0, 0, 0);
    popupLayout->addWidget(m_content);
    m_popup = new popup(popupLayout, this, CenteredOnWidget);
    m_popup->installEventFilter(this);
    connect(m_popup, &popup::keypressed, this, [this](QKeyEvent *ev) {
        if (ev->key() == Qt::Key_Escape)
            hide();
        else
            m_content->focusSearch();
    });

    connect(this, &panelbutton::leftclicked, this, [this] { toggle(); });
    connect(this, &panelbutton::rightclicked, this, [this] {
        popupMenuOnLauncher(m_menu, this, CenteredOnWidget);
    });

    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.registerObject(QLatin1String(clipboardconfig::panel_dbus_path), this,
                       QDBusConnection::ExportScriptableSlots);
    bus.connect(QLatin1String(clipboardconfig::dbus_service),
                QLatin1String(clipboardconfig::dbus_path),
                QLatin1String(clipboardconfig::dbus_interface),
                QStringLiteral("historyChanged"),
                this, SLOT(refresh()));
    bus.connect(QLatin1String(clipboardconfig::dbus_service),
                QLatin1String(clipboardconfig::dbus_path),
                QLatin1String(clipboardconfig::dbus_interface),
                QStringLiteral("pausedChanged"),
                this, SLOT(onPausedChanged(bool)));
    bus.connect(QLatin1String(clipboardconfig::dbus_service),
                QLatin1String(clipboardconfig::dbus_path),
                QLatin1String(clipboardconfig::dbus_interface),
                QStringLiteral("availabilityChanged"),
                this, SLOT(onAvailabilityChanged(bool)));

    m_watcher = new QDBusServiceWatcher(
        QLatin1String(clipboardconfig::dbus_service), bus,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this] {
        refresh();
        refreshStatus();
    });

    XdgActivation::instance();
    updateIcon();
    updateButtonState();
    refresh();
    refreshStatus();
}

void ClipboardPlugin::reloadSettings() {
    loadAppletSettings();
    updateButtonState();
}

void ClipboardPlugin::loadAppletSettings() {
    QSettings settings(QStringLiteral("Forest"), QLatin1String(clipboardconfig::settings_app));
    settings.sync();
    m_hideWhenEmpty = settings.value(QLatin1String(clipboardconfig::hide_when_empty),
                                     clipboardconfig::hide_when_empty_default).toBool();
}

void ClipboardPlugin::changeEvent(QEvent *event) {
    if (event->type() == QEvent::ThemeChange) {
        updateIcon();
        if (m_content)
            m_content->setItems(m_items, isAvailable());
    }
    panelbutton::changeEvent(event);
}

bool ClipboardPlugin::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_popup && event->type() == QEvent::Hide)
        updateButtonState();
    return panelbutton::eventFilter(watched, event);
}

void ClipboardPlugin::updateIcon() {
    static const QStringList candidates = {
        QStringLiteral("clipboard"),
        QStringLiteral("klipper"),
        QStringLiteral("edit-paste"),
        QStringLiteral("edit-paste-symbolic")
    };
    for (const QString &name : candidates) {
        if (QIcon::hasThemeIcon(name)) {
            setIcon(QIcon::fromTheme(name));
            return;
        }
    }
    setIcon(QIcon());
}

void ClipboardPlugin::updateButtonState() {
    const bool available = isAvailable();
    if (m_pauseAction) {
        const QSignalBlocker blocker(m_pauseAction);
        m_pauseAction->setChecked(m_paused);
        m_pauseAction->setEnabled(available);
    }

    const bool hasUnpinned = std::any_of(m_items.cbegin(), m_items.cend(),
                                         [](const clipboard::ClipboardItem &it) { return !it.pinned; });
    if (m_clearAction)
        m_clearAction->setEnabled(available && hasUnpinned);

    if (!available) {
        setToolTip(tr("Clipboard service unavailable"));
    } else if (m_paused) {
        setToolTip(tr("Clipboard (Paused)"));
    } else if (m_totalItemCount == 0) {
        setToolTip(tr("Clipboard — Empty"));
    } else {
        setToolTip(m_totalItemCount == 1 ? tr("Clipboard — 1 item")
                                         : tr("Clipboard — %1 items").arg(m_totalItemCount));
    }

    setVisible(!m_hideWhenEmpty || m_totalItemCount > 0 || (m_popup && m_popup->isVisible()));
}

void ClipboardPlugin::applyItems() {
    if (m_content) {
        m_content->setItems(m_items, isAvailable());
        if (m_popup && m_popup->isVisible())
            m_popup->adjustSize();
    }
    updateButtonState();
}

void ClipboardPlugin::toggle(const QString &activationToken) {
    if (!m_popup)
        return;
    if (m_popup->isVisible())
        hide();
    else
        show(activationToken);
}

void ClipboardPlugin::show(const QString &activationToken) {
    if (!m_popup || !m_content)
        return;
    if (!isVisible())
        setVisible(true);
    m_content->resetForShow();
    refresh();
    refreshStatus();
    m_popup->showpopupActivated(activationToken);
    QTimer::singleShot(0, m_content, &ClipboardPopup::focusSearch);
}

void ClipboardPlugin::hide() {
    if (m_popup)
        m_popup->closepopup();
}

void ClipboardPlugin::refresh() {
    const QString query = (m_content && m_popup && m_popup->isVisible())
        ? m_content->searchQuery().trimmed() : QString();
    const bool filtered = !query.isEmpty();
    const quint64 seq = ++m_refreshSeq;

    const QDBusMessage msg = filtered
        ? serviceCall(QStringLiteral("searchItems"), {query})
        : serviceCall(QStringLiteral("listItems"));

    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, seq, filtered](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        w->deleteLater();
        if (seq != m_refreshSeq)
            return;

        if (reply.isValid()) {
            m_dbusReachable = true;
            m_items = clipboard::fromJson(reply.value());
            if (!filtered)
                m_totalItemCount = m_items.size();
        } else {
            m_dbusReachable = false;
            m_items.clear();
            m_totalItemCount = 0;
        }
        applyItems();
    });
}

void ClipboardPlugin::refreshStatus() {
    auto *pausedWatcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(serviceCall(QStringLiteral("isPaused"))), this);
    connect(pausedWatcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<bool> reply = *w;
        w->deleteLater();
        if (reply.isValid())
            onPausedChanged(reply.value());
    });

    auto *availWatcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(serviceCall(QStringLiteral("isAvailable"))), this);
    connect(availWatcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<bool> reply = *w;
        w->deleteLater();
        onAvailabilityChanged(reply.isValid() && reply.value());
    });
}

void ClipboardPlugin::onAvailabilityChanged(bool available) {
    if (m_protocolAvailable == available)
        return;
    m_protocolAvailable = available;
    applyItems();
}

void ClipboardPlugin::onPausedChanged(bool paused) {
    m_paused = paused;
    if (m_content) {
        m_content->setPaused(paused);
        if (m_popup && m_popup->isVisible())
            m_popup->adjustSize();
    }
    updateButtonState();
}

void ClipboardPlugin::callService(const QString &method, const QVariantList &args) {
    QDBusConnection::sessionBus().asyncCall(serviceCall(method, args));
}
