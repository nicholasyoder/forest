// SPDX-License-Identifier: LGPL-3.0-or-later

#include "volumepopup.h"

#include <QButtonGroup>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QIcon>
#include <QLabel>
#include <QRadioButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

constexpr int kPopupWidth = 300;
constexpr int kMaxScrollHeight = 420;

QIcon firstThemeIcon(const QStringList &names) {
    for (const QString &name : names) {
        if (!name.isEmpty() && QIcon::hasThemeIcon(name))
            return QIcon::fromTheme(name);
    }
    return QIcon();
}

QList<volume::VolumeDevice> filterVisible(const QList<volume::VolumeDevice> &devices,
                                          const QSet<QString> &hidden) {
    QList<volume::VolumeDevice> visible;
    visible.reserve(devices.size());
    for (const volume::VolumeDevice &d : devices) {
        if (!hidden.contains(d.name) || d.isDefault)
            visible.append(d);
    }
    if (visible.isEmpty() && !devices.isEmpty())
        visible.append(devices.first());
    return visible;
}

// Re-elides on QSS font/style changes so bold labels measure with their final font.
class ElidedLabel : public QLabel {
public:
    ElidedLabel(const QString &fullText, int maxWidth, QWidget *parent = nullptr)
        : QLabel(parent), m_fullText(fullText), m_maxWidth(maxWidth) {
        updateElision();
    }

    void setFullText(const QString &fullText, const QString &tooltip = QString()) {
        m_fullText = fullText;
        m_customTooltip = tooltip;
        updateElision();
    }

protected:
    void changeEvent(QEvent *event) override {
        QLabel::changeEvent(event);
        if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
            updateElision();
    }

private:
    void updateElision() {
        const QString elided = fontMetrics().elidedText(m_fullText, Qt::ElideRight, m_maxWidth);
        if (text() != elided)
            setText(elided);
        if (!m_customTooltip.isEmpty())
            setToolTip(m_customTooltip);
        else
            setToolTip(elided != m_fullText ? m_fullText : QString());
    }

    QString m_fullText;
    QString m_customTooltip;
    int m_maxWidth = 200;
};

} // namespace

class DeviceRow : public QFrame {
    Q_OBJECT

public:
    DeviceRow(const volume::VolumeDevice &dev, bool isInput, int maxVolume, int step,
              bool showSelector, QWidget *parent = nullptr)
        : QFrame(parent), m_name(dev.name), m_isInput(isInput) {
        setObjectName(QStringLiteral("volumeRow"));

        auto *grid = new QGridLayout(this);
        grid->setContentsMargins(8, 6, 8, 6);
        grid->setHorizontalSpacing(8);
        grid->setVerticalSpacing(4);
        grid->setColumnMinimumWidth(0, 26);
        grid->setColumnStretch(1, 1);

        if (showSelector) {
            m_radio = new QRadioButton(this);
            m_radio->setObjectName(QStringLiteral("volumeDefaultRadio"));
            m_radio->setFixedSize(14, 14);
            m_radio->setToolTip(m_isInput ? tr("Set as default input") : tr("Set as default output"));
            connect(m_radio, &QRadioButton::clicked, this, [this] { emit defaultRequested(m_name); });
            grid->addWidget(m_radio, 0, 0, Qt::AlignCenter);
        }

        m_nameLabel = new ElidedLabel(dev.displayName(), 185, this);
        m_nameLabel->setObjectName(QStringLiteral("volumeName"));
        grid->addWidget(m_nameLabel, 0, 1, Qt::AlignLeft | Qt::AlignVCenter);

        m_percentLabel = new QLabel(this);
        m_percentLabel->setObjectName(QStringLiteral("volumePercent"));
        m_percentLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_percentLabel->setMinimumWidth(42);
        grid->addWidget(m_percentLabel, 0, 2, Qt::AlignRight | Qt::AlignVCenter);

        m_muteButton = new QToolButton(this);
        m_muteButton->setObjectName(QStringLiteral("volumeMuteButton"));
        m_muteButton->setAutoRaise(true);
        m_muteButton->setIconSize(QSize(16, 16));
        m_muteButton->setFixedSize(26, 26);
        connect(m_muteButton, &QToolButton::clicked, this, [this] { emit muteRequested(m_name, !m_muted); });
        if (showSelector)
            grid->addWidget(m_muteButton, 1, 0, Qt::AlignCenter);
        else
            grid->addWidget(m_muteButton, 0, 0, 2, 1, Qt::AlignCenter);

        m_slider = new QSlider(Qt::Horizontal, this);
        m_slider->setTracking(true);
        connect(m_slider, &QSlider::valueChanged, this, [this](int val) {
            m_percentLabel->setText(m_muted ? tr("Muted") : tr("%1%").arg(val));
            emit volumeRequested(m_name, val);
        });
        grid->addWidget(m_slider, 1, 1, 1, 2, Qt::AlignVCenter);

        updateDevice(dev, maxVolume, step);
    }

    const QString &deviceName() const { return m_name; }
    QRadioButton *radioButton() const { return m_radio; }

    void updateDevice(const volume::VolumeDevice &dev, int maxVolume, int step) {
        m_muted = dev.muted;

        const bool prevDefault = property("default").toBool();
        if (prevDefault != dev.isDefault) {
            setProperty("default", dev.isDefault);
            style()->unpolish(this);
            style()->polish(this);
        }

        if (m_radio) {
            QSignalBlocker b(m_radio);
            m_radio->setChecked(dev.isDefault);
        }

        QString tooltip;
        if (!dev.portDescription.isEmpty() && !dev.displayName().contains(dev.portDescription))
            tooltip = QStringLiteral("%1 (%2)").arg(dev.displayName(), dev.portDescription);
        m_nameLabel->setFullText(dev.displayName(), tooltip);

        const QIcon icon = m_isInput
            ? firstThemeIcon(volume::inputIconCandidates(dev.volume, dev.muted))
            : QIcon::fromTheme(volume::iconForLevel(dev.volume, dev.muted));
        m_muteButton->setIcon(icon);
        m_muteButton->setToolTip(dev.muted ? tr("Unmute") : tr("Mute"));

        const int sliderMax = qMax(maxVolume, dev.volume);
        m_slider->setSingleStep(step);
        m_slider->setPageStep(qMax(step * 2, 10));
        if (!m_slider->isSliderDown()) {
            QSignalBlocker b(m_slider);
            if (m_slider->maximum() != sliderMax)
                m_slider->setRange(0, sliderMax);
            m_slider->setValue(dev.volume);
            m_percentLabel->setText(dev.muted ? tr("Muted") : tr("%1%").arg(dev.volume));
        } else {
            m_percentLabel->setText(dev.muted ? tr("Muted") : tr("%1%").arg(m_slider->value()));
        }
    }

signals:
    void volumeRequested(const QString &deviceName, int percent);
    void muteRequested(const QString &deviceName, bool muted);
    void defaultRequested(const QString &deviceName);

private:
    QString m_name;
    bool m_isInput = false;
    bool m_muted = false;
    QRadioButton *m_radio = nullptr;
    ElidedLabel *m_nameLabel = nullptr;
    QLabel *m_percentLabel = nullptr;
    QToolButton *m_muteButton = nullptr;
    QSlider *m_slider = nullptr;
};

VolumePopup::VolumePopup(QWidget *parent)
    : QWidget(parent) {
    setFixedWidth(kPopupWidth);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(6, 6, 6, 6);
    outer->setSpacing(0);

    m_scroll = new QScrollArea(this);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    m_container = new QWidget;
    m_container->setObjectName(QStringLiteral("volumeList"));
    m_listLayout = new QVBoxLayout(m_container);
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    m_listLayout->setSpacing(4);
    m_scroll->setWidget(m_container);

    outer->addWidget(m_scroll);
}

void VolumePopup::setState(const volume::VolumeState &state,
                           const QSet<QString> &hiddenSinks,
                           const QSet<QString> &hiddenSources,
                           bool showInputs) {
    QList<volume::VolumeDevice> visibleSinks;
    QList<volume::VolumeDevice> visibleSources;
    if (state.connected) {
        visibleSinks = filterVisible(state.sinks, hiddenSinks);
        if (showInputs)
            visibleSources = filterVisible(state.sources, hiddenSources);
    }

    const bool showSinkSelector = visibleSinks.size() > 1;
    const bool showSourceSelector = visibleSources.size() > 1;
    const bool showHeaders = !visibleSinks.isEmpty() && !visibleSources.isEmpty();
    const bool hasAny = !visibleSinks.isEmpty() || !visibleSources.isEmpty();
    const bool hadAny = !m_sinkRows.isEmpty() || !m_sourceRows.isEmpty();

    auto matches = [](const QList<DeviceRow *> &rows, const QList<volume::VolumeDevice> &devs) {
        if (rows.size() != devs.size())
            return false;
        for (int i = 0; i < devs.size(); ++i)
            if (rows[i]->deviceName() != devs[i].name)
                return false;
        return true;
    };

    const bool sameStructure = (m_wasConnected == state.connected)
                               && (m_showingSinkSelector == showSinkSelector)
                               && (m_showingSourceSelector == showSourceSelector)
                               && (m_showingHeaders == showHeaders)
                               && (hasAny == hadAny)
                               && matches(m_sinkRows, visibleSinks)
                               && matches(m_sourceRows, visibleSources);

    if (sameStructure && hasAny) {
        for (int i = 0; i < visibleSinks.size(); ++i)
            m_sinkRows[i]->updateDevice(visibleSinks[i], state.maxVolume, state.step);
        for (int i = 0; i < visibleSources.size(); ++i)
            m_sourceRows[i]->updateDevice(visibleSources[i], state.maxVolume, state.step);
        return;
    }

    rebuild(visibleSinks, visibleSources, state, showSinkSelector, showSourceSelector);
}

void VolumePopup::rebuild(const QList<volume::VolumeDevice> &visibleSinks,
                          const QList<volume::VolumeDevice> &visibleSources,
                          const volume::VolumeState &state,
                          bool showSinkSelector,
                          bool showSourceSelector) {
    m_sinkRows.clear();
    m_sourceRows.clear();
    m_emptyLabel = nullptr;
    m_showingSinkSelector = showSinkSelector;
    m_showingSourceSelector = showSourceSelector;
    const bool showHeaders = !visibleSinks.isEmpty() && !visibleSources.isEmpty();
    m_showingHeaders = showHeaders;
    m_wasConnected = state.connected;

    while (QLayoutItem *item = m_listLayout->takeAt(0)) {
        if (QWidget *w = item->widget())
            delete w;
        delete item;
    }

    if (visibleSinks.isEmpty() && visibleSources.isEmpty()) {
        m_emptyLabel = new QLabel(state.connected ? tr("No audio devices") : tr("Audio service unavailable"), m_container);
        m_emptyLabel->setObjectName(QStringLiteral("volumeEmptyLabel"));
        m_emptyLabel->setAlignment(Qt::AlignCenter);
        m_listLayout->addWidget(m_emptyLabel);
    } else {
        if (!visibleSinks.isEmpty()) {
            if (showHeaders) {
                auto *header = new QLabel(tr("Output Devices"), m_container);
                header->setObjectName(QStringLiteral("volumeSectionHeader"));
                m_listLayout->addWidget(header);
            }

            auto *group = showSinkSelector ? new QButtonGroup(m_container) : nullptr;
            if (group)
                group->setExclusive(true);

            for (const volume::VolumeDevice &sink : visibleSinks) {
                auto *row = new DeviceRow(sink, false, state.maxVolume, state.step, showSinkSelector, m_container);
                if (group && row->radioButton())
                    group->addButton(row->radioButton());
                connect(row, &DeviceRow::volumeRequested, this, &VolumePopup::volumeRequested);
                connect(row, &DeviceRow::muteRequested, this, &VolumePopup::muteRequested);
                connect(row, &DeviceRow::defaultRequested, this, &VolumePopup::defaultSinkRequested);
                m_listLayout->addWidget(row);
                m_sinkRows.append(row);
            }
        }

        if (!visibleSources.isEmpty()) {
            if (showHeaders) {
                auto *header = new QLabel(tr("Input Devices"), m_container);
                header->setObjectName(QStringLiteral("volumeSectionHeader"));
                m_listLayout->addWidget(header);
            }

            auto *group = showSourceSelector ? new QButtonGroup(m_container) : nullptr;
            if (group)
                group->setExclusive(true);

            for (const volume::VolumeDevice &source : visibleSources) {
                auto *row = new DeviceRow(source, true, state.maxVolume, state.step, showSourceSelector, m_container);
                if (group && row->radioButton())
                    group->addButton(row->radioButton());
                connect(row, &DeviceRow::volumeRequested, this, &VolumePopup::sourceVolumeRequested);
                connect(row, &DeviceRow::muteRequested, this, &VolumePopup::sourceMuteRequested);
                connect(row, &DeviceRow::defaultRequested, this, &VolumePopup::defaultSourceRequested);
                m_listLayout->addWidget(row);
                m_sourceRows.append(row);
            }
        }
    }

    updateScrollHeight();
}

void VolumePopup::updateScrollHeight() {
    m_container->layout()->activate();
    const int contentHeight = m_container->sizeHint().height();
    m_scroll->setFixedHeight(qMin(contentHeight, kMaxScrollHeight));
    adjustSize();
    if (QWidget *win = window()) {
        if (win != this && win->isVisible())
            win->adjustSize();
    }
}

#include "volumepopup.moc"
