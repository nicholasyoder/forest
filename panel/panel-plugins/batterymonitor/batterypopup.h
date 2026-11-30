// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef BATTERYPOPUP_H
#define BATTERYPOPUP_H

#include "upowerbackend.h"

#include <QList>
#include <QWidget>

class QLabel;
class QScrollArea;
class QVBoxLayout;

class BatteryPopup : public QWidget {
    Q_OBJECT

public:
    explicit BatteryPopup(QWidget *parent = nullptr);

    void setDevices(const QList<BatteryInfo> &systemBatteries,
                    const QList<BatteryInfo> &peripheralBatteries,
                    int lowThreshold,
                    int criticalThreshold);

private:
    void addSectionHeader(const QString &title);
    void addRow(const BatteryInfo &info, int systemIndex, int systemCount,
                int lowThreshold, int criticalThreshold);

    QLabel *m_emptyLabel = nullptr;
    QScrollArea *m_scroll = nullptr;
    QWidget *m_listContainer = nullptr;
    QVBoxLayout *m_listLayout = nullptr;
};

#endif // BATTERYPOPUP_H
