// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANELTOOLTIP_H
#define PANELTOOLTIP_H

#include <QLabel>
#include <QTimer>

// Shows the QWidget::toolTip() of anything on a panel, in place of Qt's tooltips, which can't be
// placed next to a layer surface. One for all panels, so it can move between applets at once.
class PanelTooltip : public QObject
{
    Q_OBJECT

public:
    explicit PanelTooltip(QObject *parent = nullptr);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void enter(QWidget *widget);
    void setTarget(QWidget *widget);
    void leave();
    void showTip();
    void hideTip();
    void updateText();
    void setText(const QString &text);
    bool panelPopupOpen() const;

    QWidget window;
    QLabel *label;
    QWidget *target = nullptr;
    QTimer showTimer;
    QTimer warmTimer; // runs shortly after hiding: the next one shows without a delay
};

#endif // PANELTOOLTIP_H
