// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef NIGHTLIGHTPAGE_H
#define NIGHTLIGHTPAGE_H

#include "nightlightconfig.h"
#include "settings_plugin_interface.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QObject>
#include <QSpinBox>
#include <QTimeEdit>
#include <QTimer>

class SettingsBinder;
class TempSlider;

class NightLightPage : public QObject {
    Q_OBJECT

public:
    NightLightPage();
    ~NightLightPage() override;

    settings_page *get_settings_item() { return settings_item; }

private slots:
    void onServiceStateChanged(int temperature, bool enabled, bool supported);
    void queryServiceState();
    void updateVisibility();
    void updateStatus();
    void onPreviewMoved(int kelvin);
    void onPreviewFinished();

private:
    void callService(const QString &method, const QVariantList &args = {});
    NightLightConfig currentConfig() const;

    settings_page *settings_item = nullptr;
    SettingsBinder *binder = nullptr;

    QCheckBox *enabledCheck = nullptr;
    QLabel *statusState = nullptr;
    QLabel *statusDetail = nullptr;
    QComboBox *modeCombo = nullptr;
    TempSlider *nightTempSlider = nullptr;
    TempSlider *dayTempSlider = nullptr;
    QTimeEdit *startTimeEdit = nullptr;
    QTimeEdit *endTimeEdit = nullptr;
    QSpinBox *transitionSpin = nullptr;

    bool serviceReachable = false;
    bool serviceSupported = true;
    int serviceTemp = nightlightconfig::max_temp;

    bool previewing = false;
    int previewTemp = nightlightconfig::max_temp;
    int pendingPreviewTemp = -1;
    QTimer previewThrottle;
    QTimer previewKeepalive;
    QTimer statusTimer;
};

#endif // NIGHTLIGHTPAGE_H
