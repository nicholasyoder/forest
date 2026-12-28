// SPDX-License-Identifier: LGPL-3.0-or-later

#include "volumepopup.h"
#include "popupscale.h"
#include "popupwidgets.h"

#include <QButtonGroup>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QIcon>
#include <QLabel>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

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

} // namespace

class DeviceRow : public QFrame {
    Q_OBJECT

public:
    DeviceRow(const volume::VolumeDevice &dev, bool isInput, int maxVolume, int step,
              bool showSelector, QWidget *parent = nullptr)
        : QFrame(parent), m_name(dev.name), m_isInput(isInput) {
        setObjectName(QStringLiteral("volumeRow"));

        auto *grid = new QGridLayout(this);
        grid->setContentsMargins(0, 0, 0, 0);
        popupscale::setGridSpacing(grid, 6, 4);
        grid->setColumnStretch(1, 1);

        if (showSelector) {
            m_radio = new QRadioButton(this);
            m_radio->setObjectName(QStringLiteral("volumeDefaultRadio"));
            m_radio->setToolTip(m_isInput ? tr("Set as default input") : tr("Set as default output"));
            connect(m_radio, &QRadioButton::clicked, this, [this] { emit defaultRequested(m_name); });
            grid->addWidget(m_radio, 0, 0, Qt::AlignCenter);
        }

        m_nameLabel = new ElidedLabel(dev.displayName(), Qt::ElideRight, this);
        m_nameLabel->setObjectName(QStringLiteral("volumeName"));
        m_nameLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        grid->addWidget(m_nameLabel, 0, 1);

        m_percentLabel = new QLabel(this);
        m_percentLabel->setObjectName(QStringLiteral("volumePercent"));
        m_percentLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(m_percentLabel, 0, 2, Qt::AlignRight | Qt::AlignVCenter);

        m_muteButton = new QToolButton(this);
        m_muteButton->setObjectName(QStringLiteral("volumeMuteButton"));
        m_muteButton->setAutoRaise(true);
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
        updatePercentWidth();
    }

    const QString &deviceName() const { return m_name; }
    QRadioButton *radioButton() const { return m_radio; }

    void updateDevice(const volume::VolumeDevice &dev, int maxVolume, int step) {
        m_muted = dev.muted;
        const bool maxChanged = (m_maxVolume != maxVolume);
        m_maxVolume = maxVolume;
        if (maxChanged)
            updatePercentWidth();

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

protected:
    void changeEvent(QEvent *event) override {
        QFrame::changeEvent(event);
        if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
            updatePercentWidth();
    }

private:
    void updatePercentWidth() {
        if (!m_percentLabel)
            return;
        m_percentLabel->ensurePolished();
        const QFontMetrics fm(m_percentLabel->font());
        const QString maxPct = tr("%1%").arg(qMax(100, m_maxVolume));
        m_percentLabel->setMinimumWidth(qMax(fm.horizontalAdvance(maxPct), fm.horizontalAdvance(tr("Muted"))));
    }

    QString m_name;
    bool m_isInput = false;
    bool m_muted = false;
    int m_maxVolume = 100;
    QRadioButton *m_radio = nullptr;
    ElidedLabel *m_nameLabel = nullptr;
    QLabel *m_percentLabel = nullptr;
    QToolButton *m_muteButton = nullptr;
    QSlider *m_slider = nullptr;
};

VolumePopup::VolumePopup(QWidget *parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("volumePopup"));
    popupscale::watch(this);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    m_scroll = new PopupScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("volumeScroll"));

    m_container = new QWidget;
    m_container->setObjectName(QStringLiteral("volumeList"));
    m_listLayout = new QVBoxLayout(m_container);
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    popupscale::setSpacing(m_listLayout, 4);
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
    m_container->layout()->invalidate();
    m_container->layout()->activate();
    m_scroll->updateGeometry();
    updateGeometry();
    adjustSize();
    if (QWidget *win = window()) {
        if (win != this && win->isVisible())
            win->adjustSize();
    }
}

#include "volumepopup.moc"
