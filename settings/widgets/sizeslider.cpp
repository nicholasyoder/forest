// SPDX-License-Identifier: LGPL-3.0-or-later

#include "sizeslider.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>

#include <algorithm>

#include "fstyleloader.h"

namespace {
constexpr int kLiveThrottleMs = 35;
}

SizeSlider::SizeSlider(const QString &sliderName, const QString &valueName, QWidget *parent)
    : QWidget(parent)
{
    layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    slider = new QSlider(Qt::Horizontal);
    slider->setObjectName(sliderName);
    slider->setRange(foresttheme::kMinUiSize, foresttheme::kMaxUiSize);
    slider->setSingleStep(5);
    slider->setPageStep(25);

    value_label = new QLabel;
    value_label->setObjectName(valueName);
    value_label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    layout->addWidget(slider, 1);
    layout->addWidget(value_label);
    applyMetrics();

    throttle = new QTimer(this);
    throttle->setSingleShot(true);
    throttle->setInterval(kLiveThrottleMs);
    connect(throttle, &QTimer::timeout, this, [this] {
        if (pending_value >= 0) {
            const int val = pending_value;
            pending_value = -1;
            emit liveChanged(val);
        }
    });

    connect(slider, &QSlider::sliderPressed, this, [this] { dragging = true; });
    connect(slider, &QSlider::sliderMoved, this, [this](int val) {
        updateLabel(val);
        pending_value = val;
        if (!throttle->isActive())
            throttle->start();
    });
    connect(slider, &QSlider::sliderReleased, this, [this] {
        dragging = false;
        throttle->stop();
        pending_value = -1;
        updateLabel(slider->value());
        emit committed(slider->value());
    });
    connect(slider, &QSlider::valueChanged, this, [this](int val) {
        updateLabel(val);
        if (!dragging)
            emit committed(val);
    });

    setValue(foresttheme::kDefaultUiSize);
}

int SizeSlider::value() const
{
    return slider->value();
}

void SizeSlider::setValue(int percent)
{
    const int clamped = std::clamp(percent, foresttheme::kMinUiSize, foresttheme::kMaxUiSize);
    const QSignalBlocker blocker(slider);
    slider->setValue(clamped);
    updateLabel(clamped);
}

void SizeSlider::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange)
        applyMetrics();
}

void SizeSlider::hideEvent(QHideEvent *event)
{
    if (dragging) {
        dragging = false;
        throttle->stop();
        pending_value = -1;
        emit committed(slider->value());
    }
    QWidget::hideEvent(event);
}

void SizeSlider::applyMetrics()
{
    layout->setSpacing(fstyleloader::scalePx(10));
    slider->setMinimumWidth(fstyleloader::scalePx(220));
    value_label->setMinimumWidth(fstyleloader::scalePx(44));
}

void SizeSlider::updateLabel(int percent)
{
    value_label->setText(QStringLiteral("%1%").arg(percent));
}
