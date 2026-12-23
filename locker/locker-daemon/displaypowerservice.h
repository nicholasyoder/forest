// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef DISPLAYPOWERSERVICE_H
#define DISPLAYPOWERSERVICE_H

#include <QObject>

class DisplayPower;

// Exports the blank state read-only on org.forest.DisplayPower (power control is exclusive per output).
class DisplayPowerService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.DisplayPower")
public:
    explicit DisplayPowerService(DisplayPower *power, QObject *parent = nullptr);

public slots:
    Q_SCRIPTABLE bool DisplaysOff() const;

signals:
    Q_SCRIPTABLE void DisplaysOffChanged(bool off);

private:
    DisplayPower *m_power;
};

#endif // DISPLAYPOWERSERVICE_H
