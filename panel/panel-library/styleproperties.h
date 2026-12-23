// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef STYLEPROPERTIES_H
#define STYLEPROPERTIES_H

#include <QVariant>

#include <initializer_list>
#include <utility>

class QWidget;

// Sets dynamic properties, repolishing the widget and its children if any changed.
void setStyleProperties(QWidget *widget, std::initializer_list<std::pair<const char *, QVariant>> properties);

#endif // STYLEPROPERTIES_H
