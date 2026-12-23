// SPDX-License-Identifier: LGPL-3.0-or-later

#include "styleproperties.h"

#include <QApplication>
#include <QEvent>
#include <QStyle>
#include <QWidget>

// QSS matches property selectors only when polishing, and a child's rules can
// depend on the widget's properties.
static void repolish(QWidget *widget)
{
    const QList<QWidget *> widgets = QList<QWidget *>{widget} + widget->findChildren<QWidget *>();
    for (QWidget *w : widgets) {
        if (!w->testAttribute(Qt::WA_WState_Polished))
            continue; // happens when first shown
        w->style()->unpolish(w);
        w->style()->polish(w);
        QEvent event(QEvent::StyleChange); // applies changed margins and padding
        QApplication::sendEvent(w, &event);
    }
}

void setStyleProperties(QWidget *widget, std::initializer_list<std::pair<const char *, QVariant>> properties)
{
    bool changed = false;
    for (const auto &[name, value] : properties) {
        if (widget->property(name) == value)
            continue;
        widget->setProperty(name, value);
        changed = true;
    }
    if (changed)
        repolish(widget);
}
