// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FOREST_SETTINGS_UNDOBAR_H
#define FOREST_SETTINGS_UNDOBAR_H

#include <QElapsedTimer>
#include <QFrame>

class QHBoxLayout;
class QLabel;
class QPushButton;
class QTimer;
class QToolButton;

// Timed notification strip with a hover/focus-pausing countdown bar and an Undo button.
class UndoBar : public QFrame {
    Q_OBJECT
public:
    explicit UndoBar(QWidget *parent = nullptr);

    void showMessage(const QString &text, int durationMs = 8000);
    void dismiss();

signals:
    void undoRequested();

protected:
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    bool isPaused() const { return m_hovered || m_focusInside; }
    bool hasChildFocus() const;
    void updateDismissIcon();
    void updatePauseState();
    void onTick();
    void updateLayoutMetrics();

    QHBoxLayout *m_layout = nullptr;
    QLabel *m_label = nullptr;
    QPushButton *m_undoButton = nullptr;
    QToolButton *m_dismissButton = nullptr;
    QTimer *m_tickTimer = nullptr;
    QElapsedTimer m_stepTimer;
    int m_durationMs = 8000;
    int m_remainingMs = 0;
    bool m_hovered = false;
    bool m_focusInside = false;
};

#endif // FOREST_SETTINGS_UNDOBAR_H
