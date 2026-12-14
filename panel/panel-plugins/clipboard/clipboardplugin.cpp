// SPDX-License-Identifier: LGPL-3.0-or-later

#include "clipboardplugin.h"
#include "clipboardpopup.h"
#include "forestbus.h"
#include "panelanchor.h"
#include "xdgactivation.h"

#include <QAction>
#include <QDBusConnection>
#include <QDBusError>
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

ClipboardPlugin::ClipboardPlugin(ClipboardFactory *factory, QWidget *parent)
    : panelbutton(Icon, parent), m_factory(factory) {
    loadAppletSettings();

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

    QDBusConnection bus = QDBusConnection::sessionBus();
    forestbus::connectSignal(forestbus::clipboard, QStringLiteral("historyChanged"),
                             this, SLOT(refresh()));
    forestbus::connectSignal(forestbus::clipboard, QStringLiteral("pausedChanged"),
                             this, SLOT(onPausedChanged(bool)));
    forestbus::connectSignal(forestbus::clipboard, QStringLiteral("availabilityChanged"),
                             this, SLOT(onAvailabilityChanged(bool)));

    m_watcher = new QDBusServiceWatcher(
        QLatin1String(forestbus::service), bus,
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

ClipboardPlugin::~ClipboardPlugin() {
    if (m_factory)
        m_factory->unregisterInstance(this);
    delete m_popup;
}

void ClipboardPlugin::populateContextMenu(QMenu *menu, QWidget *) {
    QAction *historySettingsAction = menu->addAction(
        QIcon::fromTheme(QStringLiteral("edit-paste")), tr("History Settings"));
    connect(historySettingsAction, &QAction::triggered, this, [] {
        XdgActivation::instance()->launch(QStringLiteral("forest-settings"),
                                          {QLatin1String(clipboardconfig::service_settings_path)});
    });
    XdgActivation::instance()->watch(historySettingsAction);

    menu->addSeparator();

    const bool available = isAvailable();
    QAction *pauseAction = menu->addAction(tr("Pause recording"));
    pauseAction->setCheckable(true);
    pauseAction->setChecked(m_paused);
    pauseAction->setEnabled(available);
    connect(pauseAction, &QAction::toggled, this, [this](bool paused) {
        callService(QStringLiteral("setPaused"), {paused});
    });

    const bool hasUnpinned = std::any_of(m_items.cbegin(), m_items.cend(),
                                         [](const clipboard::ClipboardItem &it) { return !it.pinned; });
    QAction *clearAction = menu->addAction(
        QIcon::fromTheme(QStringLiteral("edit-clear-history"), QIcon::fromTheme(QStringLiteral("edit-clear"))),
        tr("Clear history"));
    clearAction->setEnabled(available && hasUnpinned);
    connect(clearAction, &QAction::triggered, this, [this] {
        callService(QStringLiteral("clear"));
    });
}

ClipboardFactory::~ClipboardFactory() {
    if (m_dbusRegistered) {
        QDBusConnection::sessionBus().unregisterObject(QLatin1String(forestbus::panel_clipboard.path));
        m_dbusRegistered = false;
    }
}

PanelApplet *ClipboardFactory::create(const PanelAppletContext &, QWidget *parent) {
    auto *applet = new ClipboardPlugin(this, parent);
    m_instances.append(applet);
    syncDbusRegistration();
    return applet;
}

void ClipboardFactory::unregisterInstance(ClipboardPlugin *instance) {
    m_instances.removeAll(instance);
    m_instances.removeAll(nullptr);
    syncDbusRegistration();
}

void ClipboardFactory::syncDbusRegistration() {
    const bool needObject = !m_instances.isEmpty();
    if (needObject && !m_dbusRegistered) {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.registerObject(QLatin1String(forestbus::panel_clipboard.path), this,
                               QDBusConnection::ExportScriptableSlots)) {
            m_dbusRegistered = true;
        } else {
            qCritical() << "Failed to register" << forestbus::panel_clipboard.path
                        << "on DBus:" << bus.lastError().message();
        }
    } else if (!needObject && m_dbusRegistered) {
        QDBusConnection::sessionBus().unregisterObject(QLatin1String(forestbus::panel_clipboard.path));
        m_dbusRegistered = false;
    }
}

void ClipboardFactory::toggle(const QString &activationToken) {
    bool anyOpen = false;
    for (const QPointer<ClipboardPlugin> &inst : std::as_const(m_instances)) {
        if (inst && inst->isPopupVisible()) {
            inst->hide();
            anyOpen = true;
        }
    }
    if (!anyOpen)
        show(activationToken);
}

void ClipboardFactory::show(const QString &activationToken) {
    if (ClipboardPlugin *target = pickPanelAppletTarget(m_instances))
        target->show(activationToken);
}

void ClipboardFactory::hide() {
    for (const QPointer<ClipboardPlugin> &inst : std::as_const(m_instances)) {
        if (inst)
            inst->hide();
    }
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

    auto *watcher = new QDBusPendingCallWatcher(
        filtered ? forestbus::callAsync(forestbus::clipboard, QStringLiteral("searchItems"), {query})
                 : forestbus::callAsync(forestbus::clipboard, QStringLiteral("listItems")),
        this);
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
        forestbus::callAsync(forestbus::clipboard, QStringLiteral("isPaused")), this);
    connect(pausedWatcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<bool> reply = *w;
        w->deleteLater();
        if (reply.isValid())
            onPausedChanged(reply.value());
    });

    auto *availWatcher = new QDBusPendingCallWatcher(
        forestbus::callAsync(forestbus::clipboard, QStringLiteral("isAvailable")), this);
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
    forestbus::callAsync(forestbus::clipboard, method, args);
}
