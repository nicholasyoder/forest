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
    connect(m_pauseAction, &QAction::toggled, this, &ClipboardPlugin::onPauseToggled);

    m_clearAction = m_menu->addAction(
        QIcon::fromTheme(QStringLiteral("edit-clear-history"), QIcon::fromTheme(QStringLiteral("edit-clear"))),
        tr("Clear history"));
    connect(m_clearAction, &QAction::triggered, this, &ClipboardPlugin::onClearRequested);

    m_content = new ClipboardPopup;
    connect(m_content, &ClipboardPopup::searchChanged, this, &ClipboardPlugin::onSearchChanged);
    connect(m_content, &ClipboardPopup::selectRequested, this, &ClipboardPlugin::onSelectRequested);
    connect(m_content, &ClipboardPopup::pinRequested, this, &ClipboardPlugin::onPinRequested);
    connect(m_content, &ClipboardPopup::removeRequested, this, &ClipboardPlugin::onRemoveRequested);
    connect(m_content, &ClipboardPopup::clearRequested, this, &ClipboardPlugin::onClearRequested);
    connect(m_content, &ClipboardPopup::pauseToggled, this, &ClipboardPlugin::onPauseToggled);
    connect(m_content, &ClipboardPopup::closeRequested, this, &ClipboardPlugin::hide);

    auto *popupLayout = new QVBoxLayout;
    popupLayout->setContentsMargins(0, 0, 0, 0);
    popupLayout->addWidget(m_content);
    m_popup = new popup(popupLayout, this, CenteredOnWidget);
    m_popup->installEventFilter(this);
    connect(m_popup, &popup::keypressed, this, [this](QKeyEvent *ev) {
        if (ev->key() == Qt::Key_Escape) {
            hide();
        } else if (m_content) {
            m_content->focusSearch();
        }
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

    m_watcher = new QDBusServiceWatcher(
        QLatin1String(clipboardconfig::dbus_service), bus,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this] {
        refresh();
        refreshPaused();
    });

    XdgActivation::instance();
    updateIcon();
    updateButtonState();
    refresh();
    refreshPaused();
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
        XdgActivation::instance();
    updateIcon();
        if (m_content)
            m_content->setItems(m_items, m_serviceAvailable);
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
    if (m_pauseAction) {
        const QSignalBlocker blocker(m_pauseAction);
        m_pauseAction->setChecked(m_paused);
        m_pauseAction->setEnabled(m_serviceAvailable);
    }

    bool hasUnpinned = false;
    for (const clipboard::ClipboardItem &it : std::as_const(m_items)) {
        if (!it.pinned) {
            hasUnpinned = true;
            break;
        }
    }
    if (m_clearAction)
        m_clearAction->setEnabled(m_serviceAvailable && hasUnpinned);

    if (!m_serviceAvailable) {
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
    refreshPaused();
    m_popup->showpopupActivated(activationToken);
    QTimer::singleShot(0, m_content, &ClipboardPopup::focusSearch);
}

void ClipboardPlugin::hide() {
    if (m_popup)
        m_popup->closepopup();
    updateButtonState();
}

void ClipboardPlugin::refresh() {
    const QString query = (m_content && m_popup && m_popup->isVisible())
        ? m_content->searchQuery().trimmed() : QString();
    const bool filtered = !query.isEmpty();
    const quint64 seq = ++m_refreshSeq;

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(clipboardconfig::dbus_service),
        QLatin1String(clipboardconfig::dbus_path),
        QLatin1String(clipboardconfig::dbus_interface),
        filtered ? QStringLiteral("searchItems") : QStringLiteral("listItems"));
    if (filtered)
        msg << query;

    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, seq, filtered](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        w->deleteLater();
        if (seq != m_refreshSeq)
            return;

        if (reply.isValid()) {
            m_serviceAvailable = true;
            m_items = clipboard::fromJson(reply.value());
            if (!filtered)
                m_totalItemCount = m_items.size();
        } else {
            m_serviceAvailable = false;
            m_items.clear();
            m_totalItemCount = 0;
        }

        if (m_content) {
            m_content->setItems(m_items, m_serviceAvailable);
            if (m_popup && m_popup->isVisible())
                m_popup->adjustSize();
        }
        updateButtonState();
    });
}

void ClipboardPlugin::refreshPaused() {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(clipboardconfig::dbus_service),
        QLatin1String(clipboardconfig::dbus_path),
        QLatin1String(clipboardconfig::dbus_interface),
        QStringLiteral("isPaused"));
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<bool> reply = *w;
        w->deleteLater();
        if (reply.isValid())
            onPausedChanged(reply.value());
    });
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

void ClipboardPlugin::onSearchChanged(const QString &) {
    refresh();
}

void ClipboardPlugin::onSelectRequested(const QString &id) {
    callService(QStringLiteral("selectItem"), {id});
    hide();
}

void ClipboardPlugin::onPinRequested(const QString &id, bool pinned) {
    callService(QStringLiteral("setPinned"), {id, pinned});
}

void ClipboardPlugin::onRemoveRequested(const QString &id) {
    callService(QStringLiteral("removeItem"), {id});
}

void ClipboardPlugin::onClearRequested() {
    callService(QStringLiteral("clear"));
}

void ClipboardPlugin::onPauseToggled(bool paused) {
    callService(QStringLiteral("setPaused"), {paused});
}

void ClipboardPlugin::callService(const QString &method, const QVariantList &args) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(clipboardconfig::dbus_service),
        QLatin1String(clipboardconfig::dbus_path),
        QLatin1String(clipboardconfig::dbus_interface),
        method);
    if (!args.isEmpty())
        msg.setArguments(args);
    QDBusConnection::sessionBus().asyncCall(msg);
}
