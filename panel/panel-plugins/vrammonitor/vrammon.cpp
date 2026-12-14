// SPDX-License-Identifier: LGPL-3.0-or-later

#include "vrammon.h"

#include <QSettings>

#include "colorconfig.h"
#include "vrammonitorconfig.h"
#include "vrampopup.h"

vrammon::vrammon(QWidget *parent) : GraphMonitor(QLatin1String(vrammonitorconfig::settings_app), parent) {}

QWidget *vrammon::createPopupContent()
{
    popupContent = new VramPopup;
    return popupContent;
}

void vrammon::onPopupAboutToShow()
{
    if (!popupContent)
        return;
    if (!activeDevice) {
        activeDevice = probe.resolve(configuredDeviceId);
        if (!activeDevice) {
            if (popupContent->setUnavailable(configuredDeviceId.isEmpty()
                                                 ? tr("No supported GPU found")
                                                 : tr("Selected GPU unavailable")))
                adjustPopupSize();
            return;
        }
    }
    const gpumetrics::GpuSample s = probe.sample(*activeDevice, true);
    if (popupContent->updateDetails(activeDevice->name, s))
        adjustPopupSize();
}

QList<QColor> vrammon::loadSeriesSettings(const QSettings &settings)
{
    namespace cfg = vrammonitorconfig;
    const QColor vram = colorconfig::read(settings, cfg::vramcolor, cfg::vramcolor_default);
    const QColor gtt = colorconfig::read(settings, cfg::gttcolor, cfg::gttcolor_default);
    if (popupContent)
        popupContent->setColors(vram, gtt, backgroundColor());

    configuredDeviceId = settings.value(cfg::device).toString().trimmed();
    activeDevice = probe.resolve(configuredDeviceId);
    const QString nextId = activeDevice ? activeDevice->id : QString();
    if (nextId != resolvedDeviceId) {
        resolvedDeviceId = nextId;
        probe.resetState();
        graph()->clear();
        if (popupContent)
            popupContent->clearHistory();
    }

    if (!activeDevice && popupContent) {
        if (popupContent->setUnavailable(configuredDeviceId.isEmpty()
                                             ? tr("No supported GPU found")
                                             : tr("Selected GPU unavailable")))
            adjustPopupSize();
    }

    return {vram};
}

QList<qreal> vrammon::sample()
{
    if (!activeDevice) {
        activeDevice = probe.resolve(configuredDeviceId);
        if (!activeDevice) {
            if (popupContent) {
                if (popupContent->setUnavailable(configuredDeviceId.isEmpty()
                                                     ? tr("No supported GPU found")
                                                     : tr("Selected GPU unavailable")))
                    adjustPopupSize();
            }
            return {};
        }
        resolvedDeviceId = activeDevice->id;
    }

    const gpumetrics::GpuSample s = probe.sample(*activeDevice, isPopupVisible());
    if (!s.valid) {
        if (popupContent) {
            if (popupContent->setUnavailable(tr("VRAM metrics unavailable")))
                adjustPopupSize();
        }
        return {};
    }

    if (popupContent) {
        if (popupContent->addSample(activeDevice->name, s, isPopupVisible()))
            adjustPopupSize();
    }

    if (s.suspended)
        return {0.0};

    if (s.vramUsedBytes && s.vramTotalBytes && *s.vramTotalBytes > 0)
        return {qBound(0.0, static_cast<qreal>(*s.vramUsedBytes) / static_cast<qreal>(*s.vramTotalBytes), 1.0)};

    if (s.gttUsedBytes && s.gttTotalBytes && *s.gttTotalBytes > 0)
        return {qBound(0.0, static_cast<qreal>(*s.gttUsedBytes) / static_cast<qreal>(*s.gttTotalBytes), 1.0)};

    return {};
}
