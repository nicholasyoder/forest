// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SIZESLIDER_H
#define SIZESLIDER_H

#include <QString>
#include <QWidget>

class QEvent;
class QHBoxLayout;
class QHideEvent;
class QLabel;
class QSlider;
class QTimer;

// Horizontal percent slider (kMinUiSize..kMaxUiSize) with live throttled drag updates.
class SizeSlider : public QWidget {
    Q_OBJECT
public:
    explicit SizeSlider(const QString &sliderName, const QString &valueName, QWidget *parent = nullptr);

    int value() const;
    void setValue(int percent);

signals:
    void liveChanged(int percent);
    void committed(int percent);

protected:
    void changeEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void applyMetrics();
    void updateLabel(int percent);

    QHBoxLayout *layout = nullptr;
    QSlider *slider = nullptr;
    QLabel *value_label = nullptr;
    QTimer *throttle = nullptr;
    int pending_value = -1;
    bool dragging = false;
};

#endif // SIZESLIDER_H
