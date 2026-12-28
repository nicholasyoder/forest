// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef POPUPSCALE_H
#define POPUPSCALE_H

#include <QtGlobal>

class QGridLayout;
class QLayout;
class QWidget;

// Scales C++-owned popup layout metrics with the global UI size
// (qApp property `_forest_ui_scale`, defaulting to 1.0) and reapplies them on
// live style changes.
namespace popupscale {

qreal scale();
int px(int basePx);

void setSpacing(QLayout *layout, int basePx);
void setGridSpacing(QGridLayout *layout, int horizontalPx, int verticalPx);
void setMargins(QLayout *layout, int left, int top, int right, int bottom);

// Re-applies all scaled spacings/margins stored under `root`.
void rescaleTree(QWidget *root);

// Installs an event filter on `root` that calls rescaleTree() on StyleChange.
void watch(QWidget *root);

} // namespace popupscale

#endif // POPUPSCALE_H
