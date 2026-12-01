// SPDX-License-Identifier: LGPL-3.0-or-later

#include "fvolume.h"
#include "panelanchor.h"
#include "volumeconfig.h"
#include "volumepopup.h"

#include <QAction>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QSettings>
#include <QVBoxLayout>
#include <QWheelEvent>

fvolume::fvolume() : panelbutton(Icon) {}

fvolume::~fvolume() {
    delete m_menu;
    delete m_popup;
}

void fvolume::setupPlug(QBoxLayout *layout, QList<QAction *> itemlist) {
    layout->addWidget(this);
    setIcon(QStringLiteral("audio-volume-muted"));

    loadPopupSettings();

    m_content = new VolumePopup;
    connect(m_content, &VolumePopup::volumeRequested, this, &fvolume::onVolumeRequested);
    connect(m_content, &VolumePopup::muteRequested, this, &fvolume::onMuteRequested);
    connect(m_content, &VolumePopup::defaultSinkRequested, this, &fvolume::onDefaultSinkRequested);
    connect(m_content, &VolumePopup::sourceVolumeRequested, this, &fvolume::onSourceVolumeRequested);
    connect(m_content, &VolumePopup::sourceMuteRequested, this, &fvolume::onSourceMuteRequested);
    connect(m_content, &VolumePopup::defaultSourceRequested, this, &fvolume::onDefaultSourceRequested);

    auto *popupLayout = new QVBoxLayout;
    popupLayout->setContentsMargins(0, 0, 0, 0);
    popupLayout->addWidget(m_content);
    m_popup = new popup(popupLayout, this, CenteredOnWidget);

    m_menu = new QMenu;
    m_menu->addActions(itemlist);
    m_menu->addAction(QIcon::fromTheme(QStringLiteral("audio-volume-muted")), tr("Toggle Mute"),
                      this, &fvolume::toggleMute);
    m_micMuteAction = m_menu->addAction(QIcon::fromTheme(QStringLiteral("microphone-sensitivity-muted"),
                                                         QIcon::fromTheme(QStringLiteral("audio-input-microphone"))),
                                        tr("Toggle Microphone Mute"),
                                        this, &fvolume::toggleMicMute);
    m_micMuteAction->setVisible(false);

    connect(this, &fvolume::leftclicked, this, [this] {
        if (m_popup->isVisible()) {
            m_popup->closepopup();
        } else {
            refresh();
            m_popup->showpopup();
        }
    });
    connect(this, &fvolume::rightclicked, this, [this] { popupMenuOnLauncher(m_menu, this, CenteredOnWidget); });
    connect(this, &fvolume::mouseReleased, this, &fvolume::handleMouseReleased);

    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(QLatin1String(volumeconfig::dbus_service),
                QLatin1String(volumeconfig::dbus_path),
                QLatin1String(volumeconfig::dbus_interface),
                QStringLiteral("stateChanged"),
                this, SLOT(refresh()));

    m_watcher = new QDBusServiceWatcher(
        QLatin1String(volumeconfig::dbus_service), bus,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &fvolume::refresh);

    updateButton();
    refresh();
}

void fvolume::reloadSettings() {
    loadPopupSettings();
    if (m_content)
        m_content->setState(m_state, m_hiddenSinks, m_hiddenSources, m_showInputs);
    refresh();
}

void fvolume::loadPopupSettings() {
    QSettings settings(QStringLiteral("Forest"), QLatin1String(volumeconfig::settings_app));
    settings.sync();
    m_showInputs = settings.value(QLatin1String(volumeconfig::show_inputs),
                                  volumeconfig::show_inputs_default).toBool();
    const QStringList sinkList = settings.value(QLatin1String(volumeconfig::hidden_sinks)).toStringList();
    m_hiddenSinks = QSet<QString>(sinkList.cbegin(), sinkList.cend());
    const QStringList sourceList = settings.value(QLatin1String(volumeconfig::hidden_sources)).toStringList();
    m_hiddenSources = QSet<QString>(sourceList.cbegin(), sourceList.cend());
}

void fvolume::refresh() {
    const quint64 seq = ++m_refreshSeq;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(volumeconfig::dbus_service),
        QLatin1String(volumeconfig::dbus_path),
        QLatin1String(volumeconfig::dbus_interface),
        QStringLiteral("getState"));
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, seq](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        w->deleteLater();
        if (seq != m_refreshSeq)
            return;

        if (reply.isValid())
            m_state = volume::fromJson(reply.value());
        else
            m_state = volume::VolumeState{};

        updateButton();
        if (m_content)
            m_content->setState(m_state, m_hiddenSinks, m_hiddenSources, m_showInputs);
    });
}

void fvolume::updateButton() {
    if (m_micMuteAction)
        m_micMuteAction->setVisible(m_state.connected && !m_state.sources.isEmpty());

    const volume::VolumeDevice *sink = m_state.connected ? m_state.activeSink() : nullptr;
    if (!sink) {
        setIcon(QStringLiteral("audio-volume-muted"));
        setToolTip(m_state.connected ? tr("No output devices") : tr("Audio service unavailable"));
        return;
    }

    setIcon(volume::iconForLevel(sink->volume, sink->muted));
    if (sink->muted)
        setToolTip(tr("%1 — Muted (%2%)").arg(sink->displayName()).arg(sink->volume));
    else
        setToolTip(tr("%1 — %2%").arg(sink->displayName()).arg(sink->volume));
}

void fvolume::callService(const QString &method, const QVariantList &args) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(volumeconfig::dbus_service),
        QLatin1String(volumeconfig::dbus_path),
        QLatin1String(volumeconfig::dbus_interface),
        method);
    if (!args.isEmpty())
        msg.setArguments(args);
    QDBusConnection::sessionBus().asyncCall(msg);
}

void fvolume::wheelEvent(QWheelEvent *event) {
    // Vertical only; hi-res wheels send deltas under one 120-unit notch.
    m_wheelAccum += event->angleDelta().y();
    if (const int steps = m_wheelAccum / 120) {
        m_wheelAccum -= steps * 120;
        callService(QStringLiteral("stepVolume"), {steps * m_state.step});
    }
    event->accept();
}

void fvolume::toggleMute() {
    callService(QStringLiteral("toggleMute"));
}

void fvolume::toggleMicMute() {
    callService(QStringLiteral("toggleMicMute"));
}

void fvolume::handleMouseReleased(QMouseEvent *event) {
    if (event->button() == Qt::MiddleButton)
        toggleMute();
}

void fvolume::onVolumeRequested(const QString &sinkName, int percent) {
    callService(QStringLiteral("setVolume"), {sinkName, percent});
}

void fvolume::onMuteRequested(const QString &sinkName, bool muted) {
    callService(QStringLiteral("setMute"), {sinkName, muted});
}

void fvolume::onDefaultSinkRequested(const QString &sinkName) {
    callService(QStringLiteral("setDefaultSink"), {sinkName});
}

void fvolume::onSourceVolumeRequested(const QString &sourceName, int percent) {
    callService(QStringLiteral("setSourceVolume"), {sourceName, percent});
}

void fvolume::onSourceMuteRequested(const QString &sourceName, bool muted) {
    callService(QStringLiteral("setSourceMute"), {sourceName, muted});
}

void fvolume::onDefaultSourceRequested(const QString &sourceName) {
    callService(QStringLiteral("setDefaultSource"), {sourceName});
}
