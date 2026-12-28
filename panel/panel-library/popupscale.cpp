// SPDX-License-Identifier: LGPL-3.0-or-later

#include "popupscale.h"

#include "panelconfig.h"

#include <QCoreApplication>
#include <QEvent>
#include <QGridLayout>
#include <QLayout>
#include <QMargins>
#include <QVariant>
#include <QWidget>

#include <cmath>

namespace popupscale {

namespace {

constexpr char kPropSpacing[] = "_forest_base_spacing";
constexpr char kPropHSpacing[] = "_forest_base_hspacing";
constexpr char kPropVSpacing[] = "_forest_base_vspacing";
constexpr char kPropMargins[] = "_forest_base_margins";

void applyLayout(QLayout *layout)
{
    if (!layout)
        return;
    bool changed = false;
    if (const QVariant sp = layout->property(kPropSpacing); sp.isValid()) {
        layout->setSpacing(px(sp.toInt()));
        changed = true;
    }
    if (auto *grid = qobject_cast<QGridLayout *>(layout)) {
        if (const QVariant hs = grid->property(kPropHSpacing); hs.isValid()) {
            grid->setHorizontalSpacing(px(hs.toInt()));
            changed = true;
        }
        if (const QVariant vs = grid->property(kPropVSpacing); vs.isValid()) {
            grid->setVerticalSpacing(px(vs.toInt()));
            changed = true;
        }
    }
    if (const QVariant mg = layout->property(kPropMargins); mg.isValid()) {
        const QMargins m = mg.value<QMargins>();
        layout->setContentsMargins(px(m.left()), px(m.top()), px(m.right()), px(m.bottom()));
        changed = true;
    }
    if (changed)
        layout->invalidate();
}

class ScaleWatcher : public QObject
{
public:
    explicit ScaleWatcher(QWidget *root) : QObject(root), m_root(root), m_scale(scale())
    {
        setObjectName(QStringLiteral("_forestPopupScaleWatcher"));
        root->installEventFilter(this);
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_root
            && (event->type() == QEvent::StyleChange
                || event->type() == QEvent::Polish
                || event->type() == QEvent::Show)) {
            const qreal cur = scale();
            if (!qFuzzyCompare(cur, m_scale)) {
                m_scale = cur;
                rescaleTree(m_root);
                m_root->updateGeometry();
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QWidget *m_root;
    qreal m_scale;
};

} // namespace

qreal scale()
{
    if (!QCoreApplication::instance())
        return 1.0;
    bool ok = false;
    const qreal v = QCoreApplication::instance()->property("_forest_ui_scale").toReal(&ok);
    return (ok && std::isfinite(v) && v > 0.0) ? v : 1.0;
}

int px(int basePx)
{
    return panelconfig::scalePx(basePx, scale());
}

void setSpacing(QLayout *layout, int basePx)
{
    if (!layout)
        return;
    layout->setProperty(kPropSpacing, basePx);
    layout->setSpacing(px(basePx));
}

void setGridSpacing(QGridLayout *layout, int horizontalPx, int verticalPx)
{
    if (!layout)
        return;
    layout->setProperty(kPropHSpacing, horizontalPx);
    layout->setProperty(kPropVSpacing, verticalPx);
    layout->setHorizontalSpacing(px(horizontalPx));
    layout->setVerticalSpacing(px(verticalPx));
}

void setMargins(QLayout *layout, int left, int top, int right, int bottom)
{
    if (!layout)
        return;
    layout->setProperty(kPropMargins, QVariant::fromValue(QMargins(left, top, right, bottom)));
    layout->setContentsMargins(px(left), px(top), px(right), px(bottom));
}

void rescaleTree(QWidget *root)
{
    if (!root)
        return;
    const QList<QLayout *> layouts = root->findChildren<QLayout *>();
    for (QLayout *l : layouts)
        applyLayout(l);
}

void watch(QWidget *root)
{
    if (!root || root->findChild<QObject *>(QStringLiteral("_forestPopupScaleWatcher"),
                                            Qt::FindDirectChildrenOnly))
        return;
    new ScaleWatcher(root);
}

} // namespace popupscale
