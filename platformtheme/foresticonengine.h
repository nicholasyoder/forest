// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <QIconEngine>
#include <QString>
#include <private/qiconloader_p.h>

// Wraps XdgIconLoader to recolor current-color-scheme and -symbolic SVGs even
// when resolved from fallback themes without FollowsColorScheme (e.g. hicolor).
class ForestIconEngine : public QIconEngine
{
public:
    explicit ForestIconEngine(const QString &iconName = QString());
    ~ForestIconEngine() override = default;

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override;
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override;
    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override;
    QSize actualSize(const QSize &size, QIcon::Mode mode, QIcon::State state) override;
    QIconEngine *clone() const override;
    bool read(QDataStream &in) override;
    bool write(QDataStream &out) const override;
    QString iconName() override;
    bool isNull() override;
    QList<QSize> availableSizes(QIcon::Mode mode, QIcon::State state) override;

private:
    ForestIconEngine(const ForestIconEngine &other);
    QString key() const override;
    void ensureLoaded();

    QString m_iconName;
    QThemeIconInfo m_info;
    uint m_key = 0;
};
