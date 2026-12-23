// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANELSEPARATOR_H
#define PANELSEPARATOR_H

#include <QFrame>

// All looks come from QSS, including its direction.
class PanelSeparator : public QFrame
{
public:
    explicit PanelSeparator(QWidget *parent = nullptr) : QFrame(parent)
    {
        setObjectName("panelSeparator");
    }
};

#endif // PANELSEPARATOR_H
