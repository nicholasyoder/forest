// SPDX-License-Identifier: LGPL-3.0-or-later

#include "gpumon.h"

#include <QSettings>

#include "gpumonitorconfig.h"
#include "gpupopup.h"
#include "colorconfig.h"

gpumon::gpumon(QWidget *parent) : GraphMonitor(QLatin1String(gpumonitorconfig::settings_app), parent) {}

QWidget *gpumon::createPopupContent()
{
    popupContent = new GpuPopup;
    return popupContent;
}

void gpumon::onPopupAboutToShow()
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

QList<QColor> gpumon::loadSeriesSettings(const QSettings &settings)
{
    namespace cfg = gpumonitorconfig;
    const QColor fg = colorconfig::read(settings, cfg::foregroundcolor, cfg::foregroundcolor_default);
    if (popupContent)
        popupContent->setColors(fg, backgroundColor());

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

    return {fg};
}

QList<qreal> gpumon::sample()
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
            if (popupContent->setUnavailable(tr("GPU metrics unavailable")))
                adjustPopupSize();
        }
        return {};
    }

    if (popupContent) {
        if (popupContent->addSample(activeDevice->name, s, isPopupVisible()))
            adjustPopupSize();
    }

    if (!s.gpuUsage)
        return {};
    return {*s.gpuUsage};
}
