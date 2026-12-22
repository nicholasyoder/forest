// SPDX-License-Identifier: LGPL-3.0-or-later

#include "panelbutton.h"

void paintPanelIcon(QPainter *painter, const QIcon &icon, const QSize &size, const QRect &bounds)
{
    QRect rect(QPoint(), size);
    rect.moveCenter(bounds.center());
    icon.paint(painter, rect);
}
