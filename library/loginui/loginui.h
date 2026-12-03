// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef LOGINUI_H
#define LOGINUI_H

#include <QColor>
#include <QFont>
#include <QFrame>
#include <QLabel>
#include <QPixmap>
#include <QRect>
#include <QSize>
#include <QString>

struct passwd;

// UI pieces shared by forest-greeter and forest-lockscreen.
namespace loginui {

// Circular avatar from an image file, or an initial on a grey disc.
QPixmap circularAvatar(const QString &path, int size, const QString &fallback);

// First GECOS field, else the username.
QString displayName(const passwd *pw);

// ~/.face, else the AccountsService icon; empty if neither exists.
QString faceIconPath(const QString &username, const QString &homeDir);

// The themed frame around a login UI.
class Card : public QFrame {
    Q_OBJECT
public:
    explicit Card(QWidget *parent = nullptr);
    void addWidget(QWidget *widget);
    void addLayout(QLayout *layout);
};

class Clock : public QLabel {
    Q_OBJECT
public:
    explicit Clock(QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void tick();
    void updateCache();

    QPixmap m_cache;
    QString m_cachedText;
    QSize m_cachedSize;
    QRect m_cachedTextRect;
    Qt::Alignment m_cachedAlignment;
    qreal m_cachedDpr = 0.0;
    QFont m_cachedFont;
    QColor m_cachedColor;
};

} // namespace loginui

#endif // LOGINUI_H
